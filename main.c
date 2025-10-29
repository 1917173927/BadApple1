// ASCII 01 Renderer from video using ffmpeg pipe (Windows)
// Build (MSVC):   cl /O2 /EHsc main.c /Fe:Ascii01.exe
// Build (MinGW):  gcc -O2 -std=c11 -Wall -Wextra -o Ascii01.exe main.c
// Run demo:       .\Ascii01.exe --demo 120 60 15
// Run with video: .\Ascii01.exe "your_video.mp4" 120 60 15 0

#define _CRT_SECURE_NO_WARNINGS

#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <io.h>
#include <fcntl.h>

static HANDLE g_console = NULL;
static int g_cursor_hidden = 0;

static void hide_cursor(int hide) {
	if (!g_console) g_console = GetStdHandle(STD_OUTPUT_HANDLE);
	CONSOLE_CURSOR_INFO info;
	if (!GetConsoleCursorInfo(g_console, &info)) return;
	info.bVisible = hide ? FALSE : TRUE;
	info.dwSize = info.dwSize == 0 ? 1 : info.dwSize;
	SetConsoleCursorInfo(g_console, &info);
	g_cursor_hidden = hide;
}

static void move_cursor_home(void) {
	if (!g_console) g_console = GetStdHandle(STD_OUTPUT_HANDLE);
	COORD origin; origin.X = 0; origin.Y = 0;
	SetConsoleCursorPosition(g_console, origin);
}

static void clear_screen(void) {
	if (!g_console) g_console = GetStdHandle(STD_OUTPUT_HANDLE);
	CONSOLE_SCREEN_BUFFER_INFO csbi;
	if (!GetConsoleScreenBufferInfo(g_console, &csbi)) return;
	DWORD size = csbi.dwSize.X * csbi.dwSize.Y;
	COORD origin = {0, 0};
	DWORD written;
	FillConsoleOutputCharacterA(g_console, ' ', size, origin, &written);
	FillConsoleOutputAttribute(g_console, csbi.wAttributes, size, origin, &written);
	SetConsoleCursorPosition(g_console, origin);
}

static volatile int g_should_quit = 0;

#ifdef _MSC_VER
#pragma comment(lib, "winmm.lib")
#endif

// -------------------- Audio (8-bit mono 22050Hz) --------------------
typedef struct AudioState {
	FILE* pipe;              // ffmpeg audio pipe
	HWAVEOUT hwo;            // waveOut handle
	WAVEHDR* headers;        // buffer headers
	int num_headers;         // number of headers
	int buffer_size;         // bytes per buffer
	volatile int running;    // thread running flag
	HANDLE thread;           // thread handle
} AudioState;

static DWORD WINAPI audio_thread_proc(LPVOID param) {
	AudioState* a = (AudioState*)param;
	const int N = a->num_headers;
	// Pre-queue buffers
	for (int i = 0; i < N && a->running && !g_should_quit; ++i) {
		WAVEHDR* hdr = &a->headers[i];
		if (hdr->dwFlags & WHDR_PREPARED) {
			waveOutUnprepareHeader(a->hwo, hdr, sizeof(WAVEHDR));
		}
		size_t got = fread(hdr->lpData, 1, (size_t)a->buffer_size, a->pipe);
		hdr->dwBufferLength = (DWORD)got;
		hdr->dwFlags = 0;
		hdr->dwLoops = 0;
		if (got == 0) break;
		waveOutPrepareHeader(a->hwo, hdr, sizeof(WAVEHDR));
		waveOutWrite(a->hwo, hdr, sizeof(WAVEHDR));
	}
	// Stream loop
	while (a->running && !g_should_quit) {
		int progressed = 0;
		for (int i = 0; i < N; ++i) {
			WAVEHDR* hdr = &a->headers[i];
			if (hdr->dwFlags & WHDR_DONE) {
				waveOutUnprepareHeader(a->hwo, hdr, sizeof(WAVEHDR));
				size_t got = fread(hdr->lpData, 1, (size_t)a->buffer_size, a->pipe);
				hdr->dwBufferLength = (DWORD)got;
				hdr->dwFlags = 0;
				hdr->dwLoops = 0;
				if (got == 0) {
					// EOF: do not queue; let remaining buffers drain
					continue;
				}
				waveOutPrepareHeader(a->hwo, hdr, sizeof(WAVEHDR));
				waveOutWrite(a->hwo, hdr, sizeof(WAVEHDR));
				progressed = 1;
			}
		}
		if (!progressed) Sleep(10);
		// Check if all buffers are drained and EOF reached
		int pending = 0;
		for (int i = 0; i < N; ++i) {
			if (!(a->headers[i].dwFlags & WHDR_DONE) && (a->headers[i].dwFlags & WHDR_PREPARED)) {
				pending++;
			}
		}
		if (pending == 0) {
			// No more queued audio; if pipe at EOF, exit
			if (feof(a->pipe)) break;
		}
	}
	return 0;
}

static int audio_start(AudioState* a, const char* video_path) {
	memset(a, 0, sizeof(*a));
	a->num_headers = 6;
	a->buffer_size = 1024; // ~46ms at 22050Hz mono u8
	a->running = 1;

	// Open ffmpeg audio pipe
	char cmd[2048];
	snprintf(cmd, sizeof(cmd),
		"ffmpeg -hide_banner -loglevel error -nostdin -re -i \"%s\" -vn -f u8 -acodec pcm_u8 -ac 1 -ar 22050 -",
		video_path);
	a->pipe = _popen(cmd, "rb");
	if (!a->pipe) {
		return -1;
	}
	_setmode(_fileno(a->pipe), _O_BINARY);

	// Open waveOut
	WAVEFORMATEX wfx;
	ZeroMemory(&wfx, sizeof(wfx));
	wfx.wFormatTag = WAVE_FORMAT_PCM;
	wfx.nChannels = 1;
	wfx.nSamplesPerSec = 22050;
	wfx.wBitsPerSample = 8; // unsigned
	wfx.nBlockAlign = (wfx.nChannels * wfx.wBitsPerSample) / 8;
	wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

	MMRESULT mm = waveOutOpen(&a->hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL);
	if (mm != MMSYSERR_NOERROR) {
		_pclose(a->pipe);
		a->pipe = NULL;
		return -2;
	}

	// Allocate headers
	a->headers = (WAVEHDR*)calloc((size_t)a->num_headers, sizeof(WAVEHDR));
	if (!a->headers) {
		waveOutClose(a->hwo);
		_pclose(a->pipe);
		a->hwo = NULL;
		a->pipe = NULL;
		return -3;
	}
	for (int i = 0; i < a->num_headers; ++i) {
		a->headers[i].lpData = (LPSTR)malloc((size_t)a->buffer_size);
		a->headers[i].dwBufferLength = (DWORD)a->buffer_size;
		a->headers[i].dwFlags = 0;
		a->headers[i].dwLoops = 0;
		if (!a->headers[i].lpData) {
			for (int j = 0; j < i; ++j) free(a->headers[j].lpData);
			free(a->headers); a->headers = NULL;
			waveOutClose(a->hwo);
			_pclose(a->pipe);
			a->hwo = NULL; a->pipe = NULL;
			return -3;
		}
	}

	// Launch thread
	a->thread = CreateThread(NULL, 0, audio_thread_proc, a, 0, NULL);
	if (!a->thread) {
		for (int i = 0; i < a->num_headers; ++i) free(a->headers[i].lpData);
		free(a->headers); a->headers = NULL;
		waveOutClose(a->hwo);
		_pclose(a->pipe);
		a->hwo = NULL; a->pipe = NULL;
		return -4;
	}
	return 0;
}

static void audio_stop(AudioState* a) {
	if (!a) return;
	a->running = 0;
	if (a->thread) {
		WaitForSingleObject(a->thread, 5000);
		CloseHandle(a->thread);
		a->thread = NULL;
	}
	if (a->hwo) {
		waveOutReset(a->hwo);
	}
	if (a->headers) {
		for (int i = 0; i < a->num_headers; ++i) {
			if (a->headers[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(a->hwo, &a->headers[i], sizeof(WAVEHDR));
			if (a->headers[i].lpData) free(a->headers[i].lpData);
		}
		free(a->headers);
		a->headers = NULL;
	}
	if (a->hwo) {
		waveOutClose(a->hwo);
		a->hwo = NULL;
	}
	if (a->pipe) {
		_pclose(a->pipe);
		a->pipe = NULL;
	}
}

static uint64_t audio_bytes_played(HWAVEOUT hwo) {
	if (!hwo) return 0;
	MMTIME mmt; ZeroMemory(&mmt, sizeof(mmt));
	mmt.wType = TIME_BYTES;
	if (waveOutGetPosition(hwo, &mmt, sizeof(mmt)) == MMSYSERR_NOERROR) {
		return (uint64_t)mmt.u.cb; // bytes played since open
	}
	return 0;
}

static BOOL WINAPI on_console_ctrl(DWORD ctrl_type) {
	(void)ctrl_type;
	g_should_quit = 1;
	return TRUE; // handle and allow cleanup
}

static size_t read_full(FILE* f, uint8_t* buf, size_t n) {
	size_t total = 0;
	while (total < n) {
		size_t got = fread(buf + total, 1, n - total, f);
		if (got == 0) break;
		total += got;
	}
	return total;
}

static void build_ffmpeg_cmd(char* out, size_t out_cap, const char* path, int w, int h, int fps) {
	// Use -re to throttle to (approx) real-time; output raw grayscale frames to stdout
	// Hide banner and only show errors
	// Note: quoting the path to support spaces
	snprintf(out, out_cap,
		"ffmpeg -hide_banner -loglevel error -nostdin -re -i \"%s\" -vf \"fps=%d,scale=%d:%d,format=gray\" -f rawvideo -pix_fmt gray -",
		path, fps, w, h);
}

static void render_frame_to_console(const uint8_t* frame, int w, int h, int invert) {
	// Build an output buffer with newlines after each row
	size_t out_len = (size_t)h * (size_t)(w + 1);
	char* out = (char*)malloc(out_len);
	if (!out) return;
	const uint8_t threshold = 127;
	size_t idx = 0;
	for (int y = 0; y < h; ++y) {
		const uint8_t* row = frame + (size_t)y * (size_t)w;
		for (int x = 0; x < w; ++x) {
			uint8_t v = row[x];
			int bright = (v > threshold) ? 1 : 0;
			if (invert) bright = !bright;
			out[idx++] = bright ? '1' : '0';
		}
		out[idx++] = '\n';
	}

	// Move to top-left and write
	move_cursor_home();
	DWORD written = 0;
	DWORD write_len = (DWORD)out_len;
	HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
	if (GetFileType(hOut) == FILE_TYPE_CHAR) {
		WriteConsoleA(hOut, out, write_len, &written, NULL);
	} else {
		// If redirected, write to stdout
		fwrite(out, 1, out_len, stdout);
		fflush(stdout);
	}
	free(out);
}

static void sleep_ms(unsigned ms) {
	Sleep(ms);
}

static uint64_t now_ms(void) {
	LARGE_INTEGER freq, counter;
	QueryPerformanceFrequency(&freq);
	QueryPerformanceCounter(&counter);
	return (uint64_t)((counter.QuadPart * 1000ULL) / (uint64_t)freq.QuadPart);
}

static int run_demo(int w, int h, int fps, int seconds, int invert) {
	uint8_t* frame = (uint8_t*)malloc((size_t)w * (size_t)h);
	if (!frame) return 1;

	uint64_t frame_interval = fps > 0 ? (1000ULL / (uint64_t)fps) : 0ULL;
	uint64_t t0 = now_ms();
	uint64_t end = t0 + (uint64_t)seconds * 1000ULL;
	int phase = 0;
	clear_screen();
	hide_cursor(1);
	while (!g_should_quit && now_ms() < end) {
		// Simple moving diagonal bands pattern
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				int v = (x + y + phase) % 256;
				frame[(size_t)y * (size_t)w + (size_t)x] = (uint8_t)v;
			}
		}
		render_frame_to_console(frame, w, h, invert);
		phase += 8;
		uint64_t start = now_ms();
		if (frame_interval > 0) {
			uint64_t elapsed = now_ms() - start;
			if (elapsed < frame_interval) sleep_ms((unsigned)(frame_interval - elapsed));
		}
	}
	hide_cursor(0);
	free(frame);
	return 0;
}

int main(int argc, char** argv) {
	SetConsoleCtrlHandler(on_console_ctrl, TRUE);
	g_console = GetStdHandle(STD_OUTPUT_HANDLE);

	if (argc < 2) {
		fprintf(stderr,
			"用法:\n"
			"  %s --demo [width height fps [invert]]\n"
			"  %s <video_path> [width height fps [invert]]\n\n"
			"说明:\n"
			"  - 使用 ffmpeg 将视频转为灰度原始帧，通过阈值渲染为仅含 0/1 的字符画，近似实时播放。\n"
			"  - invert=1 时反相显示（默认 0）。\n"
			"  - 依赖: 已安装 ffmpeg 并在 PATH 中。\n",
			argv[0], argv[0]);
		return 1;
	}

	int width = 120, height = 60, fps = 15, invert = 0;

	if (strcmp(argv[1], "--demo") == 0) {
		if (argc >= 3) width = atoi(argv[2]);
		if (argc >= 4) height = atoi(argv[3]);
		if (argc >= 5) fps = atoi(argv[4]);
		if (argc >= 6) invert = atoi(argv[5]);
		if (width <= 0) width = 120;
		if (height <= 0) height = 60;
		if (fps <= 0) fps = 15;
		int rc = run_demo(width, height, fps, 10, invert); // 10 秒示例
		return rc;
	}

	const char* path = argv[1];
	if (argc >= 3) width = atoi(argv[2]);
	if (argc >= 4) height = atoi(argv[3]);
	if (argc >= 5) fps = atoi(argv[4]);
	if (argc >= 6) invert = atoi(argv[5]);
	int disable_audio = 0;
	if (argc >= 7 && (strcmp(argv[6], "--noaudio") == 0)) disable_audio = 1;
	if (width <= 0) width = 120;
	if (height <= 0) height = 60;
	if (fps <= 0) fps = 15;

	// Prepare ffmpeg command
	char cmd[2048];
	build_ffmpeg_cmd(cmd, sizeof(cmd), path, width, height, fps);

	// Start audio (8-bit mono) using waveOut; falls back silently on failure
	AudioState audio = {0};
	int audio_ok = 0;
	if (!disable_audio) {
		audio_ok = (audio_start(&audio, path) == 0);
	}

	// Open ffmpeg pipe for video
	FILE* pipe = _popen(cmd, "rb");
	if (!pipe) {
		fprintf(stderr, "无法启动 ffmpeg，请确认已安装并在 PATH 中: %s\n", cmd);
		if (audio_ok) audio_stop(&audio);
		return 2;
	}
	// Ensure binary mode on Windows
	_setmode(_fileno(pipe), _O_BINARY);

	size_t frame_size = (size_t)width * (size_t)height;
	uint8_t* frame = (uint8_t*)malloc(frame_size);
	if (!frame) {
		fprintf(stderr, "内存分配失败\n");
		_pclose(pipe);
		return 3;
	}

	clear_screen();
	hide_cursor(1);

	// Sync parameters
	uint64_t frame_interval = fps > 0 ? (1000ULL / (uint64_t)fps) : 0ULL;
	const double samples_per_frame = (fps > 0) ? (22050.0 / (double)fps) : 0.0;
	double next_sample_target = samples_per_frame; // audio byte == sample for u8 mono
	while (!g_should_quit) {
		size_t got = read_full(pipe, frame, frame_size);
		if (got < frame_size) break; // EOF or error

		// If audio active, sync video to audio clock
		if (audio_ok && samples_per_frame > 0.0) {
			for (int spin = 0; spin < 200 && !g_should_quit; ++spin) {
				uint64_t played = audio_bytes_played(audio.hwo);
				if ((double)played >= next_sample_target) break;
				Sleep(2);
			}
		} else if (frame_interval > 0) {
			// fallback to time-based pacing
			sleep_ms((unsigned)frame_interval);
		}

		render_frame_to_console(frame, width, height, invert);
		next_sample_target += samples_per_frame;
	}

	hide_cursor(0);
	free(frame);
	_pclose(pipe);
	if (audio_ok) audio_stop(&audio);
	return 0;
}

