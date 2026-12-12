/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 *
 */

#include "common/file.h"
#include "common/events.h"
#include "common/keyboard.h"
#include "common/path.h"
#include "common/random.h"
#include "common/str.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "common/util.h"
#include "graphics/surface.h"

#include "kom/actor.h"
#include "kom/game.h"
#include "kom/input.h"
#include "kom/kom.h"
#include "kom/pacman.h"
#include "kom/panel.h"
#include "kom/screen.h"
#include "kom/sound.h"
#include "kom/video_player.h"

namespace Kom {

using Common::Path;

static const Path kPacmanPath("kom/maze_dat");

static const int16 kPacGridOriginX = 0x49;
static const int16 kPacGridOriginY = 0x0b;
static const int16 kPacGridStepX = 0x16;
static const int16 kPacGridStepY = 0x12;
static const int16 kPacBoardCopyHeight = 0xa8;
static const uint8 kPacStatusTextY = 0x62;
static const uint8 kPacStatusTextColor = 0x48;

enum PacDirection {
	kPacDirIdle = 0,
	kPacDirUp = 1,
	kPacDirRight = 2,
	kPacDirDown = 3,
	kPacDirLeft = 4
};

enum PacState {
	kPacStateInitLevel = 0,
	kPacStatePlay = 1,
	kPacStatePlayerDie = 2,
	kPacStateCompleteLevel = 3,
	kPacStatePlayAgain = 6,
	kPacStateQuit = 7
};

enum PacFrameMode {
	kPacFrameInit,
	kPacFramePlay,
	kPacFrameDeath,
	kPacFrameComplete
};

struct PacAnimState {
	PacAnimState() : frame(0), first(0), last(0), delay(0), delayReset(0) {}
	int16 frame;
	int16 first;
	int16 last;
	int16 delay;
	int16 delayReset;
};

struct PacGhostState {
	PacGhostState() : actorSlot(0), x(0), y(0), mode(0), direction(0), turnDelay(0) {}
	uint16 actorSlot;
	int16 x;
	int16 y;
	uint16 mode;
	uint16 direction;
	uint16 turnDelay;
	PacAnimState anim;
};

static const int16 kPacGhostAnimRanges[10] = {
	0, 0, 24, 35, 36, 47, 0, 11, 12, 23
};

static const int16 kPacPlayerAnimRanges[10] = {
	0, 3, 20, 27, 12, 19, 4, 11, 28, 35
};

static const byte kPacGhostSpawnSets[64] = {
	6, 0, 1, 2, 1, 3, 2, 3, 3, 8, 3, 1, 7, 5, 4, 1,
	0, 1, 1, 1, 2, 8, 2, 4, 6, 8, 3, 2, 8, 1, 4, 3,
	0, 5, 1, 2, 2, 1, 2, 1, 6, 1, 3, 4, 8, 5, 4, 3,
	1, 7, 1, 3, 2, 0, 2, 3, 7, 1, 3, 3, 8, 8, 4, 1
};

static const uint16 kPacGhostTurnChance[5] = {
	0, 2, 4, 6, 8
};

static const int16 kPacBoardViewOffsets[10] = {
	0, 0, 0, -1, 2, 0, 0, 2, -2, 0
};

static const byte kPacMazeCells[81] = {
	9, 8, 12, 9, 10, 12, 9, 8, 12,
	5, 5, 3, 2, 8, 2, 6, 5, 5,
	5, 1, 8, 10, 2, 10, 8, 4, 5,
	3, 4, 1, 10, 8, 10, 4, 1, 6,
	251, 4, 5, 11, 2, 14, 5, 1, 254,
	9, 4, 1, 10, 10, 10, 4, 1, 12,
	5, 1, 2, 10, 8, 10, 2, 4, 5,
	5, 5, 9, 8, 2, 8, 12, 5, 5,
	3, 2, 6, 3, 10, 6, 3, 2, 6
};

static const byte kPacDirectionBlockMasks[5] = {
	0, 8, 4, 2, 1
};

static const int16 kPacGhostSlowMoveDeltas[10] = {
	0, 0, 0, -1, 1, 0, 0, 1, -1, 0
};

static const int16 kPacGhostFastMoveDeltas[10] = {
	0, 0, 0, -2, 2, 0, 0, 2, -2, 0
};

static const int16 kPacKeyMoveDeltas[10] = {
	0, 0, 0, -1, 1, 0, 0, 1, -1, 0
};

static const int16 kPacPlayerMoveDeltas[10] = {
	0, 0, 0, -2, 2, 0, 0, 2, -2, 0
};

static const int16 kPacKeyholeAnimRanges[18] = {
	1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 16, 17
};

static const int16 kPacKeyBobOffsets[16] = {
	0, -3, 2, -2, 3, 0, 2, 2, 0, 3, -2, 2, -3, 0, -2, -2
};

enum PacSampleIndex {
	kPacSampleDeath = 6,
	kPacSampleKeyDeposit = 9,
	kPacSampleKeyPickup = 10,
	kPacSampleEnergizer = 12
};

static int16 pacCellIndex(int16 x, int16 y) {
	return ((uint16)(x - kPacGridOriginX) / kPacGridStepX) +
	       ((uint16)(y - kPacGridOriginY) / kPacGridStepY) * 9;
}

static bool pacIsAtIntersection(int16 x, int16 y) {
	return ((uint16)(x - kPacGridOriginX) % kPacGridStepX == 0) &&
	       ((uint16)(y - kPacGridOriginY) % kPacGridStepY == 0);
}

static void pacSetAnimRange(PacAnimState &anim, int16 first, int16 last, int16 delay) {
	anim.frame = first;
	anim.first = first;
	anim.last = last;
	anim.delay = delay;
	anim.delayReset = delay;
}

static bool pacAdvanceAnim(PacAnimState &anim) {
	if (--anim.delay != 0)
		return false;

	anim.delay = anim.delayReset;
	if (++anim.frame > anim.last) {
		anim.frame = anim.first;
		return true;
	}

	return false;
}

class PacmanMinigame : public Common::EventObserver {
public:
	PacmanMinigame(Game *game);
	int16 run();

private:
	Game *_game;
	KomEngine *_vm;
	OSystem *_system;
	PacState _state;
	int16 &_returnCode;
	bool _exitPlayLoop;
	byte _backupPalette[256 * 3];
	bool _panelEnabled;
	bool _cursorVisible;
	byte *_playerBackgrounds[5];
	byte _mazeCells[81];
	int _actorIds[14];
	SoundSample _samples[13];
	int16 _playerX;
	int16 _playerY;
	uint16 _playerDir;
	uint16 _inputDir;
	uint16 _requestedDir;
	bool _held[Common::KEYCODE_LAST];
	bool _spaceConsumed;
	uint32 _lastFrameTick;
	bool _playerVisible;
	bool _movementEnabled;
	bool _ghostVisible;
	int16 _freezeTimer;
	int16 _ghostAudioCooldown;
	PacAnimState _playerAnim;
	PacGhostState _ghosts[4];
	int16 _keyState;
	int16 _keyFrame;
	int16 _keyX;
	int16 _keyY;
	int16 _keyDir;
	int16 _keyBobFrame;
	int16 _keysRemaining;
	int16 _keyholeX;
	int16 _keyholeY;
	int16 _keyholeCollectedCount;
	int16 _exitState;
	int16 _exitX;
	int16 _exitY;
	int16 _energizerTimer;
	int16 _energizerCharges;
	int16 _viewOffsetX;
	int16 _viewOffsetY;
	int16 _playerLeft;
	int16 _playerRight;
	int16 _playerTop;
	int16 _playerBottom;
	int32 _keyLeft;
	int32 _keyRight;
	int32 _keyTop;
	int32 _keyBottom;
	int32 _exitLeft;
	int32 _exitRight;
	int32 _exitTop;
	int32 _exitBottom;
	PacAnimState _keyholeAnim;
	PacAnimState _keyPickupAnim;
	PacAnimState _exitAnim;

	Path pacPath(const char *name) const { return kPacmanPath / name; }
	bool loadPlayerBackground(int index, const char *filename);
	bool loadResources();
	void unloadResources();
	void dispatch();
	void initLevel();
	void play();
	void playerDie();
	void completeLevel();
	void playAgain();
	bool readInput();
	bool canMoveFromCell(int16 x, int16 y, int16 direction) const;
	int16 checkMovePlayer(int16 direction) const;
	bool notifyEvent(const Common::Event &event) override;
	void pollPacInput();
	void changePlayerScope();
	void updatePlayer();
	void displayPlayer();
	void updateGhosts();
	void displayGhosts();
	int chooseGhostDirection(PacGhostState &ghost);
	void changeGhostScope(PacGhostState &ghost);
	void moveGhost(PacGhostState &ghost);
	bool checkGhostPlayerCollision(const PacGhostState &ghost) const;
	void updateGhostAudio();
	void initKey();
	void setKeyNormal();
	int chooseCandidateKeyDirection(int16 dir1, int16 dir2, int16 dir3);
	void chooseNewKeyDir();
	void updateKey();
	void displayKeyhole();
	void displayKey();
	void initExit();
	void updateExit();
	void displayExit();
	void useEnergizerCharge();
	void displayEnergizerCharges();
	void drawFrame(PacFrameMode mode, const char *statusText = nullptr, bool playWinSound = false);
	void drawBoard();
	void drawActor(int actorSlot, int16 x, int16 y, int16 frame);
	void presentFrame();
	void playSfx(int sampleIndex);
};

PacmanMinigame::PacmanMinigame(Game *game) : _game(game), _vm(game->_vm), _system(game->_system),
		_state(kPacStateInitLevel), _returnCode(game->_pacmanResult), _exitPlayLoop(false),
		_panelEnabled(true), _cursorVisible(true), _playerX(0), _playerY(0), _playerDir(0), _inputDir(0),
		_requestedDir(0), _held(), _spaceConsumed(false), _lastFrameTick(0),
		_playerVisible(false), _movementEnabled(false), _ghostVisible(false),
		_freezeTimer(0), _ghostAudioCooldown(0), _keyState(0), _keyFrame(0), _keyX(0), _keyY(0),
		_keyDir(0), _keyBobFrame(0), _keysRemaining(0), _keyholeX(0), _keyholeY(0),
		_keyholeCollectedCount(0), _exitState(0), _exitX(0), _exitY(0), _energizerTimer(0),
		_energizerCharges(0), _viewOffsetX(0), _viewOffsetY(0), _playerLeft(0), _playerRight(0),
		_playerTop(0), _playerBottom(0), _keyLeft(0), _keyRight(0), _keyTop(0), _keyBottom(0),
		_exitLeft(0), _exitRight(0), _exitTop(0), _exitBottom(0) {
	for (uint i = 0; i < ARRAYSIZE(_actorIds); ++i)
		_actorIds[i] = -1;
	for (uint i = 0; i < ARRAYSIZE(_playerBackgrounds); ++i)
		_playerBackgrounds[i] = nullptr;
	memcpy(_mazeCells, kPacMazeCells, sizeof(_mazeCells));
}

int16 PacmanMinigame::run() {
	Common::EventDispatcher *dispatcher = _system->getEventManager()->getEventDispatcher();
	dispatcher->registerObserver(this, Common::EventManager::kEventManPriority + 1, false);
	_vm->screen()->backupPalette(_backupPalette);
	_cursorVisible = _vm->screen()->isCursorVisible();
	_panelEnabled = _vm->panel()->isEnabled();
	_vm->panel()->showLoading(true);
	_vm->ambientPause(true);
	_vm->screen()->showMouseCursor(false);
	_vm->panel()->enable(false);
	_vm->screen()->clearPanel();
	_game->stopNarrator();

	VideoPlayer intro(_vm);
	Path introPath = pacPath("mazeintro.smk");
	if (!Common::File::exists(introPath))
		introPath = pacPath("mazeintr.smk");
	if (Common::File::exists(introPath))
		intro.playVideo(introPath);

	if (loadResources())
		dispatch();

	unloadResources();
	dispatcher->unregisterObserver(this);
	_vm->panel()->showLoading(false);
	_vm->panel()->enable(_panelEnabled);
	_vm->screen()->showMouseCursor(_cursorVisible);
	_vm->screen()->restorePalette(_backupPalette);
	_vm->screen()->clearRoom();
	_vm->ambientPause(false);
	_vm->input()->resetInput();
	return _returnCode;
}

bool PacmanMinigame::loadPlayerBackground(int index, const char *filename) {
	FlicDecoder flic;
	if (!flic.loadFile(pacPath(filename)))
		return false;

	flic.start();
	const Graphics::Surface *frame = flic.decodeNextFrame();
	if (!frame)
		return false;

	_playerBackgrounds[index] = new byte[SCREEN_W * kPacBoardCopyHeight];
	memset(_playerBackgrounds[index], 0, SCREEN_W * kPacBoardCopyHeight);

	const int copyWidth = MIN<int>(frame->w, SCREEN_W);
	const int copyHeight = MIN<int>(frame->h, kPacBoardCopyHeight);
	for (int y = 0; y < copyHeight; ++y)
		memcpy(_playerBackgrounds[index] + y * SCREEN_W, frame->getBasePtr(0, y), copyWidth);

	return true;
}

bool PacmanMinigame::loadResources() {
	static const char *const thidneyBackgrounds[] = {
		"PAC_TH_F.FLC", "PAC_TH_N.FLC", "PAC_TH_E.FLC", "PAC_TH_S.FLC", "PAC_TH_W.FLC"
	};
	static const char *const shahronBackgrounds[] = {
		"PAC_SH_F.FLC", "PAC_SH_N.FLC", "PAC_SH_E.FLC", "PAC_SH_S.FLC", "PAC_SH_W.FLC"
	};
	const char *const *backgrounds = _game->player()->selectedChar == 0 ? thidneyBackgrounds : shahronBackgrounds;
	for (uint i = 0; i < ARRAYSIZE(_playerBackgrounds); ++i) {
		if (!loadPlayerBackground(i, backgrounds[i])) {
			warning("Could not load PAC background flic %s", backgrounds[i]);
			return false;
		}
	}

	ColorSet playerColors(pacPath(_game->player()->selectedChar == 0 ? "PAC_TH.CL" : "PAC_SH.CL"));
	_vm->screen()->useColorSet(&playerColors, 0);

	static const char *const actorFiles[] = {
		"B_PLAYER.ACT", "B_HOLE.ACT", "B_BLUE.ACT", "B_GREEN.ACT", "B_RED.ACT", "B_YELLOW.ACT",
		"B_KEY.ACT", "B_KEYDIS.ACT", "B_GATE.ACT", "B_KEYDIS.ACT", "B_KEY.ACT",
		"B_KEYHOL.ACT", "B_GREN.ACT", "P_AGAIN.ACT"
	};
	for (uint i = 0; i < ARRAYSIZE(actorFiles); ++i) {
		_actorIds[i] = _vm->actorMan()->load(pacPath(actorFiles[i]));
		Actor *actor = _vm->actorMan()->get(_actorIds[i]);
		actor->setEffect(i == 13 ? 0 : 4);
	}

	ColorSet charColors(pacPath("PAC_CHAR.CL"));
	_vm->screen()->useColorSet(&charColors, 0x80);

	static const char *const sampleFiles[] = {
		"MUSIC.RAW", "WHEREISE.RAW", "ICANCIM.RAW", "INFORIT.RAW", "GETIT.RAW", "CHASEME.RAW",
		"OHNO.RAW", "YUMYUM.RAW", "QUICKCUT.RAW", "BURP.RAW", "GULP.RAW", "ENDGAME.RAW", "LIFE2.RAW"
	};
	for (uint i = 0; i < ARRAYSIZE(sampleFiles); ++i)
		_samples[i].loadFile(pacPath(sampleFiles[i]));

	return true;
}

void PacmanMinigame::unloadResources() {
	for (SoundSample &sample : _samples)
		_vm->sound()->stopSample(sample);
	for (uint i = 0; i < ARRAYSIZE(_actorIds); ++i)
		_vm->actorMan()->unload(_actorIds[i]);
	for (uint i = 0; i < ARRAYSIZE(_playerBackgrounds); ++i) {
		delete[] _playerBackgrounds[i];
		_playerBackgrounds[i] = nullptr;
	}
}

void PacmanMinigame::dispatch() {
	bool done = false;
	while (!done && !_vm->shouldQuit()) {
		switch (_state) {
		case kPacStateInitLevel:
			initLevel();
			break;
		case kPacStatePlay:
			play();
			break;
		case kPacStatePlayerDie:
			playerDie();
			break;
		case kPacStateCompleteLevel:
			completeLevel();
			break;
		case kPacStatePlayAgain:
			playAgain();
			break;
		case kPacStateQuit:
			done = true;
			break;
		}
	}
}

void PacmanMinigame::initLevel() {
	_vm->sound()->playSampleMusic(_samples[0]);
	_playerX = 0xa1;
	_playerY = 0x65;
	_playerDir = kPacDirIdle;
	_inputDir = kPacDirIdle;
	_requestedDir = kPacDirIdle;
	_vm->input()->setMousePos(160, 84);
	_playerVisible = false;
	_movementEnabled = true;
	_ghostVisible = true;
	memcpy(_mazeCells, kPacMazeCells, sizeof(_mazeCells));
	_freezeTimer = 0;
	_ghostAudioCooldown = 0;
	_keysRemaining = 8;
	_keyholeCollectedCount = 0;
	_keyholeX = 0xf9;
	_keyholeY = 0x5d;
	_energizerCharges = 3;
	_energizerTimer = 0;
	pacSetAnimRange(_playerAnim, kPacPlayerAnimRanges[0], kPacPlayerAnimRanges[1], 2);
	pacSetAnimRange(_keyholeAnim, kPacKeyholeAnimRanges[0], kPacKeyholeAnimRanges[1], 3);
	initKey();

	const byte *spawn = kPacGhostSpawnSets + _vm->rnd()->getRandomNumber(3) * 16;
	for (int i = 0; i < 4; ++i) {
		PacGhostState &ghost = _ghosts[i];
		ghost.x = spawn[i * 4] * kPacGridStepX + kPacGridOriginX;
		ghost.y = spawn[i * 4 + 1] * kPacGridStepY + kPacGridOriginY;
		ghost.actorSlot = spawn[i * 4 + 2];
		ghost.direction = spawn[i * 4 + 3];
		ghost.mode = 0;
		changeGhostScope(ghost);
		ghost.anim.delay = ghost.anim.delayReset = 1;
	}

	initExit();
	for (int timer = 59; timer >= 0 && !_vm->shouldQuit(); --timer) {
		_viewOffsetX = kPacBoardViewOffsets[_requestedDir * 2];
		_viewOffsetY = kPacBoardViewOffsets[_requestedDir * 2 + 1];
		drawFrame(kPacFrameInit, (timer & 8) == 0 ? "Ready !!!" : nullptr);
	}

	_playerVisible = true;
	_state = kPacStatePlay;
}

void PacmanMinigame::play() {
	_lastFrameTick = 0;
	_exitPlayLoop = false;
	while (!_exitPlayLoop && !_vm->shouldQuit()) {
		const bool spacePressed = readInput();
		updatePlayer();
		if (spacePressed)
			useEnergizerCharge();
		if (_energizerTimer != 0)
			--_energizerTimer;
		updateExit();
		_viewOffsetX = kPacBoardViewOffsets[_requestedDir * 2];
		_viewOffsetY = kPacBoardViewOffsets[_requestedDir * 2 + 1];
		if (_freezeTimer != 0) {
			--_freezeTimer;
			_ghostVisible = _movementEnabled = _playerVisible = (_freezeTimer == 0);
		}
		updateGhosts();
		pacAdvanceAnim(_keyholeAnim);
		updateKey();
		updateGhostAudio();
		drawFrame(kPacFramePlay);
	}

	if (_state == kPacStatePlay)
		_state = kPacStateQuit;
	_lastFrameTick = 0;
}

void PacmanMinigame::playerDie() {
	playSfx(kPacSampleDeath);
	_vm->sound()->stopSample(_samples[0]);
	_movementEnabled = false;
	_playerVisible = false;
	for (int i = 0; i < 25 && !_vm->shouldQuit(); ++i) {
		_viewOffsetX = kPacBoardViewOffsets[_requestedDir * 2];
		_viewOffsetY = kPacBoardViewOffsets[_requestedDir * 2 + 1];
		drawFrame(kPacFrameDeath);
	}
	for (int timer = 31; timer >= 0 && !_vm->shouldQuit(); --timer) {
		_viewOffsetX = kPacBoardViewOffsets[_requestedDir * 2];
		_viewOffsetY = kPacBoardViewOffsets[_requestedDir * 2 + 1];
		drawFrame(kPacFrameDeath, (timer & 8) == 0 ? "Game Over !!!" : nullptr);
	}
	_returnCode = 0;
	_state = kPacStatePlayAgain;
}

void PacmanMinigame::completeLevel() {
	_vm->sound()->stopSample(_samples[0]);
	for (int timer = 101; timer >= 0 && !_vm->shouldQuit(); --timer) {
		_viewOffsetX = kPacBoardViewOffsets[_requestedDir * 2];
		_viewOffsetY = kPacBoardViewOffsets[_requestedDir * 2 + 1];
		updateExit();
		drawFrame(kPacFrameComplete, timer < 0x47 && (timer & 8) == 0 ? "You've Won !!!" : nullptr, timer == 0x43);
	}
	_returnCode = 1;
	_state = kPacStateQuit;
}

void PacmanMinigame::playAgain() {
	Actor *again = _vm->actorMan()->get(_actorIds[13]);
	uint16 frame = 0;
	uint16 ratio = 0x2000;

	_vm->screen()->fadeTo(0, 16);
	while (!_vm->shouldQuit() && _vm->screen()->getBrightness() != 0)
		presentFrame();
	memset(_vm->screen()->screenBuf(), 0, SCREEN_W * SCREEN_H);
	presentFrame();
	_vm->screen()->setBrightness(256);

	again->setEffect(0);
	again->setPos(0xa0, 100);

	do {
		memset(_vm->screen()->screenBuf(), 0, SCREEN_W * SCREEN_H);
		again->setRatio(ratio, ratio);
		again->setFrame(frame++);
		if (frame >= again->getFramesNum())
			frame = 0;
		if (ratio < 0x1d4c)
			again->display();
		presentFrame();
		ratio -= 0x80;
	} while (ratio > 0x03ff && !_vm->shouldQuit());

	again->setEffect(4);
	again->setRatio(1024, 1024);

	while (!_vm->shouldQuit()) {
		memset(_vm->screen()->screenBuf(), 0, SCREEN_W * SCREEN_H);
		again->setFrame(frame++);
		if (frame >= again->getFramesNum())
			frame = 0;
		again->display();
		presentFrame();

		pollPacInput();
		if (_held[Common::KEYCODE_ESCAPE] || (!_held[Common::KEYCODE_y] && _held[Common::KEYCODE_n])) {
			_state = kPacStateQuit;
			return;
		}
		if (_held[Common::KEYCODE_y]) {
			_vm->screen()->fadeTo(0, 8);
			while (!_vm->shouldQuit() && _vm->screen()->getBrightness() != 0) {
				memset(_vm->screen()->screenBuf(), 0, SCREEN_W * SCREEN_H);
				again->setFrame(frame++);
				if (frame >= again->getFramesNum())
					frame = 0;
				again->display();
				presentFrame();
			}
			memset(_vm->screen()->screenBuf(), 0, SCREEN_W * SCREEN_H);
			_vm->screen()->setBrightness(256);
			_state = kPacStateInitLevel;
			return;
		}
	}
}

bool PacmanMinigame::readInput() {
	pollPacInput();
	_vm->input()->setMousePos(160, 84);
	uint16 dir = kPacDirIdle;
	if (_held[Common::KEYCODE_ESCAPE])
		_exitPlayLoop = true;
	if (_held[Common::KEYCODE_UP])
		dir = kPacDirUp;
	else if (_held[Common::KEYCODE_RIGHT])
		dir = kPacDirRight;
	else if (_held[Common::KEYCODE_DOWN])
		dir = kPacDirDown;
	else if (_held[Common::KEYCODE_LEFT])
		dir = kPacDirLeft;

	_inputDir = dir;
	if (_requestedDir != dir) {
		bool hadRequestedDir = _requestedDir != kPacDirIdle;
		_requestedDir = dir;
		if (hadRequestedDir)
			_requestedDir = kPacDirIdle;
	}
	if (!_held[Common::KEYCODE_SPACE] || _spaceConsumed)
		return false;
	_spaceConsumed = true;
	return true;
}

bool PacmanMinigame::notifyEvent(const Common::Event &event) {
	if (event.type == Common::EVENT_FOCUS_LOST) {
		memset(_held, 0, sizeof(_held));
		_spaceConsumed = false;
	} else if (event.type == Common::EVENT_KEYDOWN || event.type == Common::EVENT_KEYUP) {
		const Common::KeyCode code = event.kbd.keycode;
		if (code > Common::KEYCODE_INVALID && code < Common::KEYCODE_LAST && !event.kbdRepeat) {
			_held[code] = event.type == Common::EVENT_KEYDOWN;
			if (code == Common::KEYCODE_SPACE && !_held[code])
				_spaceConsumed = false;
		}
	}
	return false;
}

void PacmanMinigame::pollPacInput() {
	Common::Event event;
	while (_system->getEventManager()->pollEvent(event)) {
		if (event.type == Common::EVENT_QUIT || event.type == Common::EVENT_RETURN_TO_LAUNCHER)
			return;
	}
}

bool PacmanMinigame::canMoveFromCell(int16 x, int16 y, int16 direction) const {
	if (direction == kPacDirIdle)
		return false;
	int index = pacCellIndex(x, y);
	if (index < 0 || index >= ARRAYSIZE(kPacMazeCells))
		return false;
	return (_mazeCells[index] & kPacDirectionBlockMasks[direction]) == 0;
}

int16 PacmanMinigame::checkMovePlayer(int16 direction) const {
	if (direction == kPacDirIdle)
		return 0;
	if (pacIsAtIntersection(_playerX, _playerY))
		return canMoveFromCell(_playerX, _playerY, direction) ? 1 : 0;
	return 2;
}

void PacmanMinigame::changePlayerScope() {
	_playerAnim.frame = kPacPlayerAnimRanges[_playerDir * 2];
	_playerAnim.first = kPacPlayerAnimRanges[_playerDir * 2];
	_playerAnim.last = kPacPlayerAnimRanges[_playerDir * 2 + 1];
}

void PacmanMinigame::updatePlayer() {
	int16 moveStatus = 0;
	int16 requestedMoveStatus = -1;

	_mazeCells[0x25] = 4;
	_mazeCells[0x2b] = 1;
	_mazeCells[0x1f] = 8;

	if (_inputDir == _playerDir || _inputDir == kPacDirIdle) {
		moveStatus = checkMovePlayer(_playerDir);
	} else if (_inputDir != kPacDirIdle) {
		if ((_playerDir == kPacDirUp || _playerDir == kPacDirDown) &&
				(_inputDir == kPacDirUp || _inputDir == kPacDirDown)) {
			moveStatus = 1;
			_playerDir = _inputDir;
			changePlayerScope();
		} else if ((_playerDir == kPacDirRight || _playerDir == kPacDirLeft || _playerDir == kPacDirIdle) &&
				(_inputDir == kPacDirRight || _inputDir == kPacDirLeft)) {
			moveStatus = 1;
			_playerDir = _inputDir;
			changePlayerScope();
		} else {
			requestedMoveStatus = checkMovePlayer(_inputDir);
			if (requestedMoveStatus == 0) {
				moveStatus = checkMovePlayer(_playerDir);
			} else {
				moveStatus = 1;
				if (requestedMoveStatus == 1) {
					_playerDir = _inputDir;
					changePlayerScope();
				}
			}
		}
	}

	const bool canMove = moveStatus != 0;
	_playerVisible = canMove;
	if (canMove && _movementEnabled) {
		_playerX += kPacPlayerMoveDeltas[_playerDir * 2];
		_playerY += kPacPlayerMoveDeltas[_playerDir * 2 + 1];
	}

	_playerLeft = _playerX - 4;
	_playerRight = _playerX + 4;
	_playerTop = _playerY - 3;
	_playerBottom = _playerY + 3;

	_mazeCells[0x25] = 5;
	_mazeCells[0x2b] = 5;
	_mazeCells[0x1f] = 10;

	if (_keyState == 2) {
		int keyCell = pacCellIndex(_playerX, _playerY);
		if (keyCell >= 0 && keyCell < ARRAYSIZE(kPacMazeCells) && (_mazeCells[keyCell] & 0xf0) != 0) {
			--_keysRemaining;
			++_keyholeCollectedCount;
			pacSetAnimRange(_keyholeAnim, kPacKeyholeAnimRanges[(_keyholeCollectedCount & 0x7fff) * 2],
				kPacKeyholeAnimRanges[(_keyholeCollectedCount & 0x7fff) * 2 + 1], 3);
			if (_keysRemaining == 4) {
				_vm->sound()->setSamplePitch(_samples[0], 0xc000);
				playSfx(kPacSampleEnergizer);
				_vm->sound()->setSamplePitch(_samples[kPacSampleEnergizer], 0x5555);
				++_energizerCharges;
			}
			if (_keysRemaining == 0) {
				_keyState = 4;
				_exitState = 1;
			} else {
				_keyState = 0;
			}
			playSfx(kPacSampleKeyDeposit);
		}
	}

	if (_exitState == 1 && !(_exitRight < _playerLeft || _playerRight < _exitLeft ||
			_exitBottom < _playerTop || _playerBottom < _exitTop)) {
		_exitState = 2;
		pacSetAnimRange(_exitAnim, 5, 9, 4);
		_exitPlayLoop = true;
		_state = kPacStateCompleteLevel;
	}
}

void PacmanMinigame::displayPlayer() {
	if (_energizerTimer & 1)
		return;
	if (_playerVisible)
		pacAdvanceAnim(_playerAnim);
	drawActor(0, _playerX + _viewOffsetX, _playerY + _viewOffsetY + 13, _playerAnim.frame);
}

void PacmanMinigame::updateGhosts() {
	for (int i = 0; i < 4; ++i) {
		PacGhostState &ghost = _ghosts[i];
		if (ghost.mode >= 2)
			continue;
		if (pacIsAtIntersection(ghost.x, ghost.y)) {
			if (ghost.turnDelay != 0) {
				--ghost.turnDelay;
				chooseGhostDirection(ghost);
			} else {
				const int chanceIndex = MIN<uint16>(ghost.actorSlot, ARRAYSIZE(kPacGhostTurnChance) - 1);
				if (_vm->rnd()->getRandomNumber(15) < kPacGhostTurnChance[chanceIndex]) {
					if (!canMoveFromCell(ghost.x, ghost.y, ghost.direction))
						chooseGhostDirection(ghost);
				} else {
					chooseGhostDirection(ghost);
				}
			}
		}
		if (_ghostVisible) {
			moveGhost(ghost);
			if (ghost.mode == 0 && checkGhostPlayerCollision(ghost)) {
				_state = kPacStatePlayerDie;
				_exitPlayLoop = true;
			}
		}
	}
}

void PacmanMinigame::displayGhosts() {
	for (int i = 0; i < 4; ++i) {
		PacGhostState &ghost = _ghosts[i];
		if (ghost.x == 9999)
			continue;
		if (_ghostVisible || ghost.mode > 1)
			pacAdvanceAnim(ghost.anim);
		if (ghost.mode == 3 && ghost.anim.frame == 7) {
			ghost.turnDelay = 15;
			ghost.direction = kPacDirRight;
			ghost.mode = 0;
			changeGhostScope(ghost);
			ghost.anim.delay = ghost.anim.delayReset = 1;
		}
		drawActor(2 + ghost.actorSlot - 1, ghost.x + _viewOffsetX, ghost.y + _viewOffsetY + 12, ghost.anim.frame);
	}
}

int PacmanMinigame::chooseGhostDirection(PacGhostState &ghost) {
	const bool canUp = canMoveFromCell(ghost.x, ghost.y, kPacDirUp);
	const bool canRight = canMoveFromCell(ghost.x, ghost.y, kPacDirRight);
	const bool canDown = canMoveFromCell(ghost.x, ghost.y, kPacDirDown);
	const bool canLeft = canMoveFromCell(ghost.x, ghost.y, kPacDirLeft);
	const bool playerRight = ghost.x < _playerX;
	const bool playerLeft = _playerX < ghost.x;
	const bool playerBelow = ghost.y < _playerY;
	const bool playerAbove = _playerY < ghost.y;
	const bool sameRow = ghost.y == _playerY;
	int newDir = ghost.direction;

	if (ghost.mode == 0) {
		switch (ghost.direction) {
		case kPacDirUp:
			if (!canLeft && !canUp && !canRight) {
				newDir = kPacDirDown;
			} else if (playerAbove && canUp) {
				newDir = kPacDirUp;
			} else if (playerRight && canRight) {
				newDir = kPacDirRight;
			} else if (playerLeft && canLeft) {
				newDir = kPacDirLeft;
			} else if (!canLeft && !canRight) {
				newDir = kPacDirUp;
			} else {
				newDir = _vm->rnd()->getRandomBit() ? kPacDirLeft : kPacDirRight;
				if (newDir == kPacDirRight && !canRight)
					newDir = kPacDirLeft;
				else if (!canLeft)
					newDir = kPacDirRight;
			}
			break;
		case kPacDirRight:
			if (ghost.turnDelay != 0) {
				newDir = canRight ? kPacDirRight : kPacDirLeft;
			} else if (!canDown && !canRight && !canUp) {
				newDir = kPacDirLeft;
			} else if ((playerRight || sameRow) && canRight) {
				newDir = kPacDirRight;
			} else if (playerAbove && canUp) {
				newDir = kPacDirUp;
			} else if (playerBelow && canDown) {
				newDir = kPacDirDown;
			} else if (!canDown && !canUp) {
				newDir = kPacDirRight;
			} else {
				newDir = _vm->rnd()->getRandomBit() ? kPacDirDown : kPacDirUp;
				if (newDir == kPacDirUp && !canUp)
					newDir = kPacDirDown;
				else if (!canDown)
					newDir = kPacDirUp;
			}
			break;
		case kPacDirDown:
			if (!canLeft && !canDown && !canRight) {
				newDir = kPacDirUp;
			} else if (playerBelow && canDown) {
				newDir = kPacDirDown;
			} else if (playerRight && canRight) {
				newDir = kPacDirRight;
			} else if (playerLeft && canLeft) {
				newDir = kPacDirLeft;
			} else if (!canLeft && !canRight) {
				newDir = kPacDirDown;
			} else {
				newDir = _vm->rnd()->getRandomBit() ? kPacDirLeft : kPacDirRight;
				if (newDir == kPacDirRight && !canRight)
					newDir = kPacDirLeft;
				else if (!canLeft)
					newDir = kPacDirRight;
			}
			break;
		case kPacDirLeft:
			if (ghost.turnDelay != 0) {
				newDir = canLeft ? kPacDirLeft : kPacDirRight;
			} else if (!canDown && !canLeft && !canUp) {
				newDir = kPacDirRight;
			} else if ((playerLeft || sameRow) && canLeft) {
				newDir = kPacDirLeft;
			} else if (playerAbove && canUp) {
				newDir = kPacDirUp;
			} else if (playerBelow && canDown) {
				newDir = kPacDirDown;
			} else if (!canDown && !canUp) {
				newDir = kPacDirLeft;
			} else {
				newDir = _vm->rnd()->getRandomBit() ? kPacDirDown : kPacDirUp;
				if (newDir == kPacDirUp && !canUp)
					newDir = kPacDirDown;
				else if (!canDown)
					newDir = kPacDirUp;
			}
			break;
		}
	}

	if (ghost.direction != newDir) {
		ghost.direction = newDir;
		changeGhostScope(ghost);
	}
	return newDir;
}

void PacmanMinigame::changeGhostScope(PacGhostState &ghost) {
	if (ghost.mode != 0)
		return;
	ghost.anim.frame = kPacGhostAnimRanges[ghost.direction * 2] + (ghost.anim.frame - ghost.anim.first);
	ghost.anim.first = kPacGhostAnimRanges[ghost.direction * 2];
	ghost.anim.last = kPacGhostAnimRanges[ghost.direction * 2 + 1];
}

void PacmanMinigame::moveGhost(PacGhostState &ghost) {
	if (_energizerTimer != 0 || ghost.mode != 0)
		return;
	if (_keysRemaining < 5) {
		ghost.x |= 1;
		ghost.y |= 1;
	}
	const int16 *deltas = _keysRemaining < 5 ? kPacGhostFastMoveDeltas : kPacGhostSlowMoveDeltas;
	ghost.x += deltas[ghost.direction * 2];
	ghost.y += deltas[ghost.direction * 2 + 1];
}

bool PacmanMinigame::checkGhostPlayerCollision(const PacGhostState &ghost) const {
	if (_energizerTimer != 0)
		return false;
	return !((ghost.x + 4) < _playerLeft || _playerRight < (ghost.x - 4) ||
		(ghost.y + 4) < _playerTop || _playerBottom < (ghost.y - 4));
}

void PacmanMinigame::updateGhostAudio() {
	if (_energizerTimer != 0)
		return;
	if (_ghostAudioCooldown > 0) {
		--_ghostAudioCooldown;
		return;
	}
	if (_vm->rnd()->getRandomNumber(63) < 4) {
		int sample = _vm->rnd()->getRandomNumber(4);
		if (sample == 4)
			sample = 7;
		_ghostAudioCooldown = 0x78;
		playSfx(1 + sample);
	}
}

void PacmanMinigame::initKey() {
	_keyState = 0;
	_keyFrame = 3;
	_keyBobFrame = 0;
	pacSetAnimRange(_keyPickupAnim, 0, 1, 2);
}

void PacmanMinigame::setKeyNormal() {
	_keyState = 1;
	_keyFrame = 3;
	_keyX = _vm->rnd()->getRandomNumber(8) * kPacGridStepX + kPacGridOriginX;
	_keyY = _vm->rnd()->getRandomNumber(8) * kPacGridStepY + kPacGridOriginY;
	_keyDir = _vm->rnd()->getRandomNumberRng(1, 3);
}

int PacmanMinigame::chooseCandidateKeyDirection(int16 dir1, int16 dir2, int16 dir3) {
	int dirs[3] = { dir1, dir2, dir3 };
	bool allowed[3];
	for (int i = 0; i < 3; ++i)
		allowed[i] = canMoveFromCell(_keyX, _keyY, dirs[i]);
	if (!allowed[0] && !allowed[1] && !allowed[2])
		return 99;

	for (int tries = 0; tries < 2; ++tries) {
		int index = _vm->rnd()->getRandomNumber(2);
		if (allowed[index])
			return dirs[index];
	}
	for (int i = 0; i < 3; ++i)
		if (allowed[i])
			return dirs[i];
	return 99;
}

void PacmanMinigame::chooseNewKeyDir() {
	switch (_keyDir) {
	case kPacDirUp:
		_keyDir = chooseCandidateKeyDirection(kPacDirUp, kPacDirRight, kPacDirLeft);
		if (_keyDir == 99)
			_keyDir = kPacDirDown;
		break;
	case kPacDirRight:
		_keyDir = chooseCandidateKeyDirection(kPacDirRight, kPacDirUp, kPacDirDown);
		if (_keyDir == 99)
			_keyDir = kPacDirLeft;
		break;
	case kPacDirDown:
		_keyDir = chooseCandidateKeyDirection(kPacDirDown, kPacDirRight, kPacDirLeft);
		if (_keyDir == 99)
			_keyDir = kPacDirUp;
		break;
	case kPacDirLeft:
		_keyDir = chooseCandidateKeyDirection(kPacDirLeft, kPacDirUp, kPacDirDown);
		if (_keyDir == 99)
			_keyDir = kPacDirRight;
		break;
	}
}

void PacmanMinigame::updateKey() {
	_keyBobFrame = (_keyBobFrame + 1) & 7;
	switch (_keyState) {
	case 0:
		if (_keyFrame-- == 0)
			setKeyNormal();
		break;
	case 1:
		if (pacIsAtIntersection(_keyX, _keyY))
			chooseNewKeyDir();
		_keyX += kPacKeyMoveDeltas[_keyDir * 2];
		_keyY += kPacKeyMoveDeltas[_keyDir * 2 + 1];
		break;
	case 2:
		_keyX = _playerX;
		_keyY = _playerY;
		break;
	}
	pacAdvanceAnim(_keyPickupAnim);
	_keyLeft = _keyX - 4;
	_keyRight = _keyX + 4;
	_keyTop = _keyY - 2;
	_keyBottom = _keyY + 2;
	if (_keyState == 1 && !(_keyRight < _playerLeft || _playerRight < _keyLeft ||
			_keyBottom < _playerTop || _playerBottom < _keyTop)) {
		_keyState = 2;
		playSfx(kPacSampleKeyPickup);
	}
}

void PacmanMinigame::displayKeyhole() {
	if (_keyState != 2)
		return;
	drawActor(11, _keyholeX + _viewOffsetX, _keyholeY + _viewOffsetY, 0);
	drawActor(11, _keyholeX + _viewOffsetX - 0xb0, _keyholeY + _viewOffsetY, 0);
}

void PacmanMinigame::displayKey() {
	if (_keyState == 0 || _keyState == 4)
		return;
	int bob = _keyBobFrame * 2;
	drawActor(10, _keyX + _viewOffsetX + kPacKeyBobOffsets[bob],
		_keyY + _viewOffsetY + 7 + kPacKeyBobOffsets[bob + 1], _keyPickupAnim.frame);
}

void PacmanMinigame::initExit() {
	_exitState = 0;
	pacSetAnimRange(_exitAnim, 0, 4, 4);
	_exitX = _vm->rnd()->getRandomNumber(8) * kPacGridStepX + kPacGridOriginX;
	_exitY = _vm->rnd()->getRandomNumber(8) * kPacGridStepY + kPacGridOriginY;
}

void PacmanMinigame::updateExit() {
	if (_exitState != 0) {
		if (_exitState < 2) {
			if (_exitAnim.frame != 4)
				pacAdvanceAnim(_exitAnim);
		} else if (_exitState == 2 && pacAdvanceAnim(_exitAnim)) {
			pacSetAnimRange(_exitAnim, 9, 9, 0);
		}
	}
	_exitLeft = _exitX - 4;
	_exitRight = _exitX + 4;
	_exitTop = _exitY - 2;
	_exitBottom = _exitY + 2;
}

void PacmanMinigame::displayExit() {
	if (_exitState != 0)
		drawActor(1, _exitX + _viewOffsetX, _exitY + _viewOffsetY + 10, _exitAnim.frame);
}

void PacmanMinigame::useEnergizerCharge() {
	if (_energizerTimer == 0 && _energizerCharges != 0) {
		--_energizerCharges;
		_energizerTimer = 100;
		_vm->screen()->pulseFade();
		playSfx(kPacSampleEnergizer);
	}
}

void PacmanMinigame::displayEnergizerCharges() {
	int16 y = 100;
	for (int i = 0; i < _energizerCharges; ++i) {
		drawActor(12, 0x130, y, 0);
		y += 0x16;
	}
}

void PacmanMinigame::drawFrame(PacFrameMode mode, const char *statusText, bool playWinSound) {
	drawBoard();

	switch (mode) {
	case kPacFrameInit:
		displayKeyhole();
		displayGhosts();
		displayPlayer();
		drawActor(9, 0x12e, 0x26, _keyholeAnim.frame);
		displayEnergizerCharges();
		break;
	case kPacFramePlay:
		displayExit();
		displayKeyhole();
		displayGhosts();
		displayPlayer();
		drawActor(9, 0x12e, 0x26, _keyholeAnim.frame);
		displayKey();
		displayEnergizerCharges();
		_vm->screen()->writeText(_vm->screen()->screenBuf(), "                                                      ", 0, 0, kPacStatusTextColor, false);
		break;
	case kPacFrameDeath:
		displayKeyhole();
		displayGhosts();
		displayPlayer();
		displayExit();
		drawActor(9, 0x12e, 0x26, _keyholeAnim.frame);
		displayKey();
		displayEnergizerCharges();
		break;
	case kPacFrameComplete:
		displayExit();
		displayKeyhole();
		displayGhosts();
		drawActor(9, 0x12e, 0x26, _keyholeAnim.frame);
		displayEnergizerCharges();
		break;
	}

	if (statusText)
		_vm->screen()->writeTextCentered(_vm->screen()->screenBuf(), statusText, kPacStatusTextY, kPacStatusTextColor, false);
	if (playWinSound)
		playSfx(kPacSampleKeyDeposit);
	presentFrame();
}

void PacmanMinigame::drawBoard() {
	byte *buf = _vm->screen()->screenBuf();
	const byte *background = _playerBackgrounds[MIN<uint16>(_requestedDir, ARRAYSIZE(_playerBackgrounds) - 1)];
	for (int y = 0; y < kPacBoardCopyHeight; ++y)
		memcpy(buf + y * SCREEN_W, background + y * SCREEN_W, SCREEN_W);
}

void PacmanMinigame::drawActor(int actorSlot, int16 x, int16 y, int16 frame) {
	if (actorSlot < 0 || actorSlot >= (int)ARRAYSIZE(_actorIds) || _actorIds[actorSlot] < 0)
		return;
	Actor *actor = _vm->actorMan()->get(_actorIds[actorSlot]);
	actor->setPos(x, y);
	actor->setFrame(frame);
	actor->display();
}

void PacmanMinigame::presentFrame() {
	_system->copyRectToScreen(_vm->screen()->screenBuf(), SCREEN_W, 0, 0, SCREEN_W, SCREEN_H);
	_vm->screen()->gfxUpdate(false);

	const uint32 frameTicks = 2;
	while (_lastFrameTick && _vm->input()->getTimerTicks() - _lastFrameTick < frameTicks && !_vm->shouldQuit()) {
		pollPacInput();
		_system->delayMillis(1);
	}
	_lastFrameTick = _vm->input()->getTimerTicks();
}

void PacmanMinigame::playSfx(int sampleIndex) {
	if (sampleIndex >= 0 && sampleIndex < (int)ARRAYSIZE(_samples))
		_vm->sound()->playSampleSFX(_samples[sampleIndex], false);
}

int16 runPacmanMinigame(Game *game) {
	PacmanMinigame pacman(game);
	return pacman.run();
}

} // End of namespace Kom
