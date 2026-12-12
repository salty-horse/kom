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

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 *
 */

#include "common/array.h"
#include "common/events.h"
#include "common/system.h"
#include "common/keyboard.h"
#include "common/textconsole.h"
#include "common/path.h"
#include "common/stream.h"

#include "graphics/surface.h"
#include "graphics/palette.h"
#include "graphics/paletteman.h"
#include "video/video_decoder.h"
#include "video/smk_decoder.h"

#include "kom/kom.h"
#include "kom/screen.h"
#include "kom/sound.h"
#include "kom/video_player.h"

using Common::Path;

namespace Kom {

class WindowFlicDecoder::WindowTrack : public FlicVideoTrack {
public:
	using FlicVideoTrack::FlicVideoTrack;
	const byte *_background = nullptr;

	void handleFrame() override;

private:
	Common::Array<byte> _chunk;
	void decodeWindowRuns(uint32 size);
};

bool WindowFlicDecoder::loadStream(Common::SeekableReadStream *stream) {
	close();
	stream->skip(4);
	const uint16 type = stream->readUint16LE();
	const uint16 frames = stream->readUint16LE();
	const uint16 width = stream->readUint16LE();
	const uint16 height = stream->readUint16LE();
	const uint16 depth = stream->readUint16LE();
	if (type != 0xaf12 || !frames || width != SCREEN_W || (height != ROOM_H && height != SCREEN_H) || depth != 8) {
		delete stream;
		return false;
	}

	addTrack(new WindowTrack(stream, frames, width, height));
	return true;
}

void WindowFlicDecoder::setBackground(const byte *background) {
	static_cast<WindowTrack *>(getTrack(0))->_background = background;
}

void WindowFlicDecoder::WindowTrack::decodeWindowRuns(uint32 size) {
	const byte *src = _chunk.data();
	const byte *end = src + size;
	for (int y = 0; y < getHeight(); ++y) {
		byte *dst = (byte *)_surface->getBasePtr(0, y);
		const byte *bg = _background && y < ROOM_H ? _background + y * SCREEN_W : nullptr;
		if (src == end)
			error("Missing KOM FLIC scanline");
		++src; // Obsolete packet count
		for (int x = 0; x < SCREEN_W;) {
			if (end - src < 2)
				error("Truncated KOM FLIC byte run");
			const int run = (int8)*src++;
			const int count = ABS(run);
			if (!count || count > SCREEN_W - x || (run < 0 && count > end - src))
				error("Invalid KOM FLIC byte run");

			if (run > 0) {
				if (bg && !*src)
					memcpy(dst + x, bg + x, count);
				else
					memset(dst + x, *src, count);
				++src;
			} else {
				// KOM checks transparency only if the literal run starts with zero.
				if (bg && !*src) {
					for (int i = 0; i < count; ++i)
						dst[x + i] = src[i] ? src[i] : bg[x + i];
				} else {
					memcpy(dst + x, src, count);
				}
				src += count;
			}
			x += count;
		}
	}
}

void WindowFlicDecoder::WindowTrack::handleFrame() {
	const uint16 chunks = _fileStream->readUint16LE();
	const uint16 delay = _fileStream->readUint16LE();
	if (delay)
		_frameDelay = delay;
	_fileStream->skip(6);

	for (uint i = 0; i < chunks; ++i) {
		const uint32 size = _fileStream->readUint32LE();
		const uint16 type = _fileStream->readUint16LE();
		if (size < 6 || size - 6 > _fileStream->size() - _fileStream->pos())
			error("Invalid KOM FLIC chunk");

		const uint32 length = size - 6;
		if (type == 4 || type == 18) { // External palette and unused thumbnail
			_fileStream->skip(length);
			continue;
		}
		if (type != 7 && type != 15)
			error("Unsupported KOM FLIC chunk %u", type);
		if (length > _chunk.size())
			_chunk.resize(length);
		if (length < 2 || _fileStream->read(_chunk.data(), length) != length)
			error("Truncated KOM FLIC chunk");

		if (type == 15) { // BRUN
			decodeWindowRuns(length);
			continue;
		}

		// SS2: only newly written pixels can expose the background.
		decodeDeltaFLC(_chunk.data());
		if (_background) {
			for (const auto &rect : _dirtyRects) {
				if (rect.top >= ROOM_H)
					continue;
				byte *dst = (byte *)_surface->getBasePtr(0, rect.top);
				const byte *bg = _background + rect.top * SCREEN_W;
				for (int x = rect.left; x < rect.right; ++x) {
					if (!dst[x])
						dst[x] = bg[x];
				}
			}
		}
		clearDirtyRects();
	}
}

VideoPlayer::VideoPlayer(KomEngine *vm) : _vm(vm),
	_smk() {
	_eventMan = _vm->_system->getEventManager();
}

void VideoPlayer::processEvents() {
	Common::Event curEvent;

	while (_eventMan->pollEvent(curEvent)) {
		switch (curEvent.type) {
		case Common::EVENT_KEYDOWN:
			if (curEvent.kbd.keycode == Common::KEYCODE_SPACE)
				_skipVideo = true;
			break;
		case Common::EVENT_RBUTTONDOWN:
			_skipVideo = true;
			break;

		case Common::EVENT_RETURN_TO_LAUNCHER:
		case Common::EVENT_QUIT:
			_skipVideo = true;
			_vm->quitGame();
			break;
		default:
			break;
		}
	}
}

bool VideoPlayer::playVideo(const Path &filename) {
	_skipVideo = false;
	byte *background = nullptr;
	byte backupPalette[256 * 3];

	// Backup the palette
	_vm->screen()->backupPalette(backupPalette);

	// Figure out which player to use, based on extension

	Common::String basename = filename.baseName();
	if (basename.hasSuffix("smk")) {
		_player = &_smk;

		if (!_player->loadFile(filename))
			error("Could not load video file: %s\n", filename.toString().c_str());

	// Flic files have associated color set and audio files
	} else {
		_player = &_flic;

		if (!_player->loadFile(filename))
			error("Could not load video file: %s\n", filename.toString().c_str());

		basename.chop(3);
		Path filenameWithoutExt = filename.getParent() / basename;

		ColorSet *cs = new ColorSet(filenameWithoutExt.append("cl"));
		_vm->screen()->useColorSet(cs, 0, /* applyImmediately */ true);
		delete cs;

		_vm->sound()->playFileSFX(filenameWithoutExt.append("raw"), &_soundHandle);

		background = _vm->screen()->createZoomBlur(160, 100);
		_flic.setBackground(background);
	}

	_vm->_system->fillScreen(0);
	_player->start();

	while (!_player->endOfVideo() && !_skipVideo && !_vm->shouldQuit()) {
		processEvents();
		processFrame();
	}

	// Sound sample should continue playing after video is done
	// (for example, when talking to the pixie)
	if (_skipVideo)
		_vm->sound()->stopHandle(_soundHandle);

	_player->close();

	delete[] background;

	_vm->_system->fillScreen(0);
	_vm->_system->updateScreen();

	// Restore the palette
	_vm->screen()->restorePalette(backupPalette);

	return true;
}

void VideoPlayer::processFrame() {
	const Graphics::Surface *frame = _player->decodeNextFrame();

	// No frame decoded - this could be if the video is over, but the
	// audio track is still playing. e.g. kom/cutsconv/in2/in201t0.smk
	if (frame == NULL) {
		_vm->_system->delayMillis(10);
		return;
	}

	Graphics::Surface *screen = _vm->_system->lockScreen();

	if (_player->hasDirtyPalette() && _player == &_smk) {
		_vm->_system->getPaletteManager()->setPalette(_smk.getPalette(), 0, 256);
	}

	const int height = _player == &_flic ? ROOM_H : (int)frame->h;
	for (int y = 0; y < height; ++y)
		memcpy(screen->getBasePtr(0, y), frame->getBasePtr(0, y), frame->w);

	_vm->_system->unlockScreen();

	// Update the screen
	_vm->_system->updateScreen();

	// Wait before showing the next frame
	_vm->_system->delayMillis(_player->getTimeToNextFrame());
}

void VideoPlayer::loadTalkVideo(const Path &filename, byte *background) {
	if (!_flic.loadFile(filename))
		error("Could not load video file: %s\n", filename.toString().c_str());
	_flic.setBackground(background);
	_flic.start();
}

void VideoPlayer::drawTalkFrame(int frame) {
	const Graphics::Surface *surface = NULL;

	if (_flic.getCurFrame() + 1 >= frame) {
		_flic.rewind();
	}

	// Seek to frame
	while (_flic.getCurFrame() + 1 != frame) {
		surface = _flic.decodeNextFrame();
	}

	_vm->screen()->drawTalkFrame(surface);
}

void VideoPlayer::drawTalkFrameCycle() {
	if (_flic.endOfVideo())
		_flic.rewind();

	const Graphics::Surface *surface = _flic.decodeNextFrame();
	_vm->screen()->drawTalkFrame(surface);
}

} // End of namespace Kom
