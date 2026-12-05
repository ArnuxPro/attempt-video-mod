#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Windows.h>
#include <mmsystem.h>
#include <string>
#include <cwchar>

using namespace geode::prelude;

// Persistent node that watches the video and closes it when it ends (or ESC is pressed)
class VideoWatcher : public CCNode {
public:
	bool m_playing = false;

	static VideoWatcher* get() {
		static VideoWatcher* inst = nullptr;
		if (!inst) {
			inst = new VideoWatcher();
			inst->init();
			inst->retain();
			SceneManager::get()->keepAcrossScenes(inst);
			inst->schedule(schedule_selector(VideoWatcher::tick), 0.1f);
		}
		return inst;
	}

	void stop() {
		mciSendStringW(L"stop gdvid", nullptr, 0, nullptr);
		mciSendStringW(L"close gdvid", nullptr, 0, nullptr);
		m_playing = false;
	}

	void start(std::filesystem::path const& path, int volumePercent) {
		stop();

		std::wstring open = L"open \"" + path.wstring() + L"\" type mpegvideo alias gdvid";
		if (mciSendStringW(open.c_str(), nullptr, 0, nullptr) != 0) {
			log::error("Attempt Video: could not open video {}", path.string());
			return;
		}

		int vol = std::clamp(volumePercent, 0, 100) * 10; // MCI uses 0-1000
		std::wstring setVol = L"setaudio gdvid volume to " + std::to_wstring(vol);
		mciSendStringW(setVol.c_str(), nullptr, 0, nullptr);

		if (mciSendStringW(L"play gdvid fullscreen", nullptr, 0, nullptr) != 0) {
			// fall back to windowed playback
			if (mciSendStringW(L"play gdvid", nullptr, 0, nullptr) != 0) {
				log::error("Attempt Video: could not play video");
				stop();
				return;
			}
		}
		m_playing = true;
	}

	void tick(float) {
		if (!m_playing) return;

		if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
			stop();
			return;
		}

		wchar_t buf[64] = {0};
		mciSendStringW(L"status gdvid mode", buf, 63, nullptr);
		if (wcscmp(buf, L"playing") != 0 && wcscmp(buf, L"paused") != 0) {
			stop();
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
			VideoWatcher::get()->start(path, vol);
		}
	}

	void onQuit() {
		VideoWatcher::get()->stop();
		PlayLayer::onQuit();
	}
};
