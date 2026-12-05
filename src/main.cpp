#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cwchar>
#include <string>

using namespace geode::prelude;

// Persistent node: owns the video overlay windows, handles skip button / ESC,
// detects the end of the video and resumes the level.
class VideoWatcher : public CCNode {
public:
	bool m_playing = false;
	bool m_pausedLevel = false;
	bool m_wasMouseDown = false;
	float m_elapsed = 0.f;
	HWND m_black = nullptr;
	HWND m_button = nullptr;

	static VideoWatcher* get() {
		static VideoWatcher* inst = nullptr;
		if (!inst) {
			inst = new VideoWatcher();
			inst->init();
			inst->retain();
			SceneManager::get()->keepAcrossScenes(inst);
			inst->schedule(schedule_selector(VideoWatcher::tick), 0.03f);
		}
		return inst;
	}

	static std::wstring mciString(std::wstring const& cmd) {
		wchar_t buf[256] = {0};
		if (mciSendStringW(cmd.c_str(), buf, 255, nullptr) != 0) return L"";
		return buf;
	}

	void closeVideo() {
		if (m_button) { DestroyWindow(m_button); m_button = nullptr; }
		mciSendStringW(L"stop gdvid", nullptr, 0, nullptr);
		mciSendStringW(L"close gdvid", nullptr, 0, nullptr);
		if (m_black) { DestroyWindow(m_black); m_black = nullptr; }
		m_playing = false;
	}

	// resume = true -> also unpause the level if we paused it
	void stop(bool resume) {
		closeVideo();
		if (m_pausedLevel) {
			m_pausedLevel = false;
			if (resume) {
				if (auto scene = CCDirector::get()->getRunningScene()) {
					if (auto pause = scene->getChildByType<PauseLayer>(0)) {
						pause->onResume(nullptr);
					}
				}
			}
		}
	}

	bool start(std::filesystem::path const& path, int volumePercent) {
		closeVideo();

		// area of the game window (client area, in screen coordinates)
		int ax = 0, ay = 0;
		int aw = GetSystemMetrics(SM_CXSCREEN), ah = GetSystemMetrics(SM_CYSCREEN);
		HWND game = GetForegroundWindow();
		RECT cr;
		if (game && GetClientRect(game, &cr) && cr.right > 0 && cr.bottom > 0) {
			POINT tl{0, 0};
			ClientToScreen(game, &tl);
			ax = tl.x; ay = tl.y; aw = cr.right; ah = cr.bottom;
		}

		std::wstring file = path.wstring();
		std::wstring openCmd = L"open \"" + file + L"\" type mpegvideo alias gdvid style popup";
		if (mciSendStringW(openCmd.c_str(), nullptr, 0, nullptr) != 0) {
			openCmd = L"open \"" + file + L"\" type mpegvideo alias gdvid";
			if (mciSendStringW(openCmd.c_str(), nullptr, 0, nullptr) != 0) {
				log::error("Attempt Video: could not open {}", path.string());
				return false;
			}
		}

		int vol = std::clamp(volumePercent, 0, 100) * 10; // MCI volume is 0-1000
		std::wstring volCmd = L"setaudio gdvid volume to " + std::to_wstring(vol);
		mciSendStringW(volCmd.c_str(), nullptr, 0, nullptr);

		// fit the video inside the game window, keeping its aspect ratio
		int vw = 0, vh = 0;
		{
			int l = 0, t = 0, r = 0, b = 0;
			auto src = mciString(L"where gdvid source");
			if (swscanf(src.c_str(), L"%d %d %d %d", &l, &t, &r, &b) == 4) {
				vw = r - l; vh = b - t;
			}
		}
		int w = aw, h = ah;
		if (vw > 0 && vh > 0) {
			double s = (std::min)(static_cast<double>(aw) / vw, static_cast<double>(ah) / vh);
			w = static_cast<int>(vw * s);
			h = static_cast<int>(vh * s);
		}
		int x = ax + (aw - w) / 2;
		int y = ay + (ah - h) / 2;

		HINSTANCE inst = GetModuleHandleW(nullptr);
		DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;

		// black backdrop over the game
		m_black = CreateWindowExW(ex, L"STATIC", L"", WS_POPUP | WS_VISIBLE | SS_BLACKRECT,
			ax, ay, aw, ah, nullptr, nullptr, inst, nullptr);

		// video window
		HWND vid = nullptr;
		auto hs = mciString(L"status gdvid window handle");
		if (!hs.empty()) vid = reinterpret_cast<HWND>(static_cast<UINT_PTR>(std::wcstoull(hs.c_str(), nullptr, 10)));
		bool ok;
		if (vid) {
			SetWindowLongPtrW(vid, GWL_STYLE, WS_POPUP | WS_VISIBLE);
			SetWindowPos(vid, HWND_TOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOACTIVATE);
			std::wstring dest = L"put gdvid destination at 0 0 " + std::to_wstring(w) + L" " + std::to_wstring(h);
			mciSendStringW(dest.c_str(), nullptr, 0, nullptr);
			ok = mciSendStringW(L"play gdvid", nullptr, 0, nullptr) == 0;
		} else {
			ok = mciSendStringW(L"play gdvid fullscreen", nullptr, 0, nullptr) == 0;
		}
		if (!ok) {
			log::error("Attempt Video: could not play video");
			closeVideo();
			return false;
		}

		// skip button, top-right corner of the game window (created last so it is on top)
		if (vid) {
			int bw = 110, bh = 36;
			m_button = CreateWindowExW(ex, L"BUTTON", L"Skip >>", WS_POPUP | WS_VISIBLE | BS_PUSHBUTTON,
				ax + aw - bw - 16, ay + 16, bw, bh, nullptr, nullptr, inst, nullptr);
			if (m_button) {
				SetWindowPos(m_button, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
			}
		}

		m_elapsed = 0.f;
		m_wasMouseDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
		m_playing = true;
		return true;
	}

	void tick(float dt) {
		if (!m_playing) return;
		m_elapsed += dt;

		// ESC skips
		if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
			stop(true);
			return;
		}

		// click on the skip button
		bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
		if (m_button) {
			SetWindowPos(m_button, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
			if (down && !m_wasMouseDown) {
				POINT p;
				RECT r;
				if (GetCursorPos(&p) && GetWindowRect(m_button, &r) && PtInRect(&r, p)) {
					m_wasMouseDown = down;
					stop(true);
					return;
				}
			}
		}
		m_wasMouseDown = down;

		// video finished?
		if (m_elapsed > 0.5f) {
			auto mode = mciString(L"status gdvid mode");
			if (mode != L"playing" && mode != L"paused" && mode != L"seeking") {
				stop(true);
			}
		}
	}
};

class $modify(AttemptVideoPlayLayer, PlayLayer) {
	struct Fields {
		int lastTriggered = -1;
	};

	void resetLevel() {
		PlayLayer::resetLevel();

		auto mod = Mod::get();
		if (!mod->getSettingValue<bool>("enabled")) return;

		auto path = mod->getSettingValue<std::filesystem::path>("video");
		if (path.empty() || !std::filesystem::exists(path)) return;

		int64_t interval = mod->getSettingValue<int64_t>("interval");
		if (interval < 1) interval = 1;

		int attempts = m_attempts;
		if (attempts > 1 && attempts % interval == 0 && attempts != m_fields->lastTriggered) {
			m_fields->lastTriggered = attempts;
			int vol = static_cast<int>(mod->getSettingValue<int64_t>("volume"));
			if (VideoWatcher::get()->start(path, vol) && mod->getSettingValue<bool>("pause-level")) {
				Loader::get()->queueInMainThread([] {
					auto watcher = VideoWatcher::get();
					if (!watcher->m_playing) return;
					if (auto pl = PlayLayer::get()) {
						pl->pauseGame(false);
						watcher->m_pausedLevel = true;
					}
				});
			}
		}
	}

	void onQuit() {
		VideoWatcher::get()->stop(false);
		PlayLayer::onQuit();
	}
};
