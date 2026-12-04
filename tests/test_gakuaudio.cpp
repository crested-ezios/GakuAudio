// SPDX-License-Identifier: MIT
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "GakuAudio.h"
#include "GakuPlugin.h"
#include "GakuPluginMetadata.h"
#include "GkAudioMetadata.hpp"
#include "GakuAudioEngine.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
	std::vector<uint8_t> MakeTestWavPcm16(uint32_t sampleRate, uint32_t channels, double seconds, double freqHz, bool extensible = false)
	{
		const uint32_t totalFrames = static_cast<uint32_t>(sampleRate * seconds);
		const uint16_t bps = 16;
		const uint16_t blockAlign = static_cast<uint16_t>(channels * (bps / 8));
		const uint32_t dataBytes = totalFrames * blockAlign;
		const uint32_t fmtSize = extensible ? 40u : 16u;
		const uint32_t riffSize = 4u + (8u + fmtSize) + (8u + dataBytes);

		std::vector<uint8_t> out;
		out.reserve(riffSize + 8);
		auto pushBytes = [&](const void* p, size_t n)
		{
			const auto* b = static_cast<const uint8_t*>(p);
			out.insert(out.end(), b, b + n);
		};
		auto pushU16 = [&](uint16_t v) { pushBytes(&v, 2); };
		auto pushU32 = [&](uint32_t v) { pushBytes(&v, 4); };

		pushBytes("RIFF", 4);
		pushU32(riffSize);
		pushBytes("WAVEfmt ", 8);
		pushU32(fmtSize);
		pushU16(extensible ? 0xFFFEu : 1u);
		pushU16(static_cast<uint16_t>(channels));
		pushU32(sampleRate);
		pushU32(sampleRate * blockAlign);
		pushU16(blockAlign);
		pushU16(bps);
		if (extensible)
		{
			pushU16(22);
			pushU16(bps);
			pushU32(3); // stereo mask
			pushU16(1); // PCM subformat tag
			const uint8_t guidRest[14] = {0x00,0x00,0x00,0x00,0x10,0x00,0x80,0x00,0x00,0xAA,0x00,0x38,0x9B,0x71};
			pushBytes(guidRest, 14);
		}
		pushBytes("data", 4);
		pushU32(dataBytes);
		for (uint32_t i = 0; i < totalFrames; ++i)
		{
			const float sample = 0.45f * std::sinf(static_cast<float>(2.0 * GakuAudio::kPi * freqHz * i / sampleRate));
			const int16_t q = static_cast<int16_t>(std::lrintf(sample * 32767.0f));
			for (uint32_t c = 0; c < channels; ++c) pushU16(static_cast<uint16_t>(q));
		}
		return out;
	}

	std::vector<uint8_t> MakeSyntheticId3v2Mp3(const std::string& title, const std::string& artist, const std::vector<uint8_t>& pngCover)
	{
		auto syncsafe = [](uint32_t v, uint8_t out[4])
		{
			out[0] = static_cast<uint8_t>((v >> 21) & 0x7F);
			out[1] = static_cast<uint8_t>((v >> 14) & 0x7F);
			out[2] = static_cast<uint8_t>((v >> 7) & 0x7F);
			out[3] = static_cast<uint8_t>(v & 0x7F);
		};
		auto be32 = [](uint32_t v, std::vector<uint8_t>& dst)
		{
			dst.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
			dst.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
			dst.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
			dst.push_back(static_cast<uint8_t>(v & 0xFF));
		};
		std::vector<uint8_t> frames;
		auto addTextFrame = [&](const char id[4], const std::string& val)
		{
			frames.insert(frames.end(), id, id + 4);
			be32(static_cast<uint32_t>(1 + val.size()), frames);
			frames.push_back(0); frames.push_back(0);
			frames.push_back(3); // UTF-8
			frames.insert(frames.end(), val.begin(), val.end());
		};
		addTextFrame("TIT2", title);
		addTextFrame("TPE1", artist);

		std::vector<uint8_t> apic;
		apic.push_back(0); // encoding
		const char* mime = "image/png";
		apic.insert(apic.end(), mime, mime + std::strlen(mime) + 1);
		apic.push_back(3); // Front cover
		apic.push_back(0); // empty description
		apic.insert(apic.end(), pngCover.begin(), pngCover.end());
		frames.insert(frames.end(), {'A','P','I','C'});
		be32(static_cast<uint32_t>(apic.size()), frames);
		frames.push_back(0); frames.push_back(0);
		frames.insert(frames.end(), apic.begin(), apic.end());

		std::vector<uint8_t> mp3;
		mp3.insert(mp3.end(), {'I','D','3', 3, 0, 0});
		uint8_t ss[4]{};
		syncsafe(static_cast<uint32_t>(frames.size()), ss);
		mp3.insert(mp3.end(), ss, ss + 4);
		mp3.insert(mp3.end(), frames.begin(), frames.end());

		// Append 10 CBR MPEG1 Layer3 128kbps 44100Hz stereo frames (417 bytes each)
		// Header: 0xFF 0xFB 0x90 0x00 (sync, MPEG1, L3, no crc, 128kbps=9, 44100=0, pad=0)
		for (int f = 0; f < 10; ++f)
		{
			mp3.push_back(0xFF);
			mp3.push_back(0xFB);
			mp3.push_back(0x90);
			mp3.push_back(0x00);
			mp3.resize(mp3.size() + 413, 0x00);
		}
		return mp3;
	}

	std::vector<uint8_t> MakeSyntheticFlac(uint32_t sampleRate, uint64_t totalSamples,
		const std::string& title, const std::string& artist, const std::vector<uint8_t>& jpegCover)
	{
		std::vector<uint8_t> out = {'f','L','a','C'};
		// STREAMINFO (type 0, 34 bytes, not last)
		out.push_back(0x00);
		out.push_back(0); out.push_back(0); out.push_back(34);
		std::vector<uint8_t> si(34, 0);
		si[10] = static_cast<uint8_t>((sampleRate >> 12) & 0xFF);
		si[11] = static_cast<uint8_t>((sampleRate >> 4) & 0xFF);
		si[12] = static_cast<uint8_t>(((sampleRate & 0x0F) << 4) | ((1) << 1) | 0); // ch=2
		si[13] = static_cast<uint8_t>((15 << 4) | ((totalSamples >> 32) & 0x0F));
		si[14] = static_cast<uint8_t>((totalSamples >> 24) & 0xFF);
		si[15] = static_cast<uint8_t>((totalSamples >> 16) & 0xFF);
		si[16] = static_cast<uint8_t>((totalSamples >> 8) & 0xFF);
		si[17] = static_cast<uint8_t>(totalSamples & 0xFF);
		out.insert(out.end(), si.begin(), si.end());

		// VORBIS_COMMENT (type 4)
		std::vector<uint8_t> vc;
		auto le32 = [&](uint32_t v)
		{
			vc.push_back(static_cast<uint8_t>(v & 0xFF));
			vc.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
			vc.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
			vc.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
		};
		le32(4); vc.insert(vc.end(), {'t','e','s','t'});
		le32(2);
		std::string c1 = "TITLE=" + title;
		std::string c2 = "ARTIST=" + artist;
		le32(static_cast<uint32_t>(c1.size())); vc.insert(vc.end(), c1.begin(), c1.end());
		le32(static_cast<uint32_t>(c2.size())); vc.insert(vc.end(), c2.begin(), c2.end());
		out.push_back(0x04);
		out.push_back(static_cast<uint8_t>((vc.size() >> 16) & 0xFF));
		out.push_back(static_cast<uint8_t>((vc.size() >> 8) & 0xFF));
		out.push_back(static_cast<uint8_t>(vc.size() & 0xFF));
		out.insert(out.end(), vc.begin(), vc.end());

		// PICTURE (type 6, last=1)
		std::vector<uint8_t> pic;
		auto be32 = [&](uint32_t v)
		{
			pic.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
			pic.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
			pic.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
			pic.push_back(static_cast<uint8_t>(v & 0xFF));
		};
		be32(3);
		std::string mime = "image/jpeg";
		be32(static_cast<uint32_t>(mime.size()));
		pic.insert(pic.end(), mime.begin(), mime.end());
		be32(0); // desc
		be32(64); be32(64); be32(24); be32(0);
		be32(static_cast<uint32_t>(jpegCover.size()));
		pic.insert(pic.end(), jpegCover.begin(), jpegCover.end());
		out.push_back(0x86);
		out.push_back(static_cast<uint8_t>((pic.size() >> 16) & 0xFF));
		out.push_back(static_cast<uint8_t>((pic.size() >> 8) & 0xFF));
		out.push_back(static_cast<uint8_t>(pic.size() & 0xFF));
		out.insert(out.end(), pic.begin(), pic.end());
		return out;
	}

	double ComputeRms(const std::vector<float>& stereo)
	{
		double sumSq = 0.0;
		for (float v : stereo) sumSq += static_cast<double>(v) * static_cast<double>(v);
		return std::sqrt(sumSq / static_cast<double>((std::max<size_t>)(1, stereo.size())));
	}

	std::filesystem::path ResolvePluginDllPath()
	{
		std::error_code ec;
		wchar_t envBuf[32768]{};
		const DWORD envLen = GetEnvironmentVariableW(L"GAKUAUDIO_TEST_DLL", envBuf, static_cast<DWORD>(std::size(envBuf)));
		if (envLen > 0 && envLen < std::size(envBuf))
		{
			const std::filesystem::path p(envBuf);
			if (std::filesystem::is_regular_file(p, ec)) return p;
		}

		wchar_t exeBuf[32768]{};
		const DWORD exeLen = GetModuleFileNameW(nullptr, exeBuf, static_cast<DWORD>(std::size(exeBuf)));
		if (exeLen > 0 && exeLen < std::size(exeBuf))
		{
			const std::filesystem::path sibling =
				std::filesystem::path(exeBuf).parent_path().parent_path() / L"native" / L"GakuAudio.dll";
			if (std::filesystem::is_regular_file(sibling, ec)) return sibling;
		}

		const std::filesystem::path cwdDll = std::filesystem::current_path(ec) / L"build" / L"native" / L"GakuAudio.dll";
		if (std::filesystem::is_regular_file(cwdDll, ec)) return cwdDll;
		return {};
	}

	void TestPluginDllAbiAndMetadata()
	{
		const std::filesystem::path dllPath = ResolvePluginDllPath();
		if (dllPath.empty())
		{
			std::printf("[INFO] Skipping DLL ABI & metadata test (build\\native\\GakuAudio.dll not present)\n");
			return;
		}

		HMODULE mod = LoadLibraryW(dllPath.c_str());
		assert(mod != nullptr);

		auto queryFn = reinterpret_cast<FnGakuPlugin_Query>(GetProcAddress(mod, "GakuPlugin_Query"));
		assert(queryFn != nullptr);
		GakuPluginDescriptor desc{};
		assert(queryFn(999u, sizeof(desc), &desc) == GAKU_E_VERSION);
		assert(queryFn(GAKU_ABI_VERSION, sizeof(desc), nullptr) != GAKU_OK);
		assert(queryFn(GAKU_ABI_VERSION, sizeof(desc) - 1u, &desc) == GAKU_E_SIZE);
		assert(queryFn(GAKU_ABI_VERSION, sizeof(desc), &desc) == GAKU_OK);
		assert(desc.abiVersion == GAKU_ABI_VERSION);
		assert(desc.structSize == sizeof(GakuPluginDescriptor));
		assert(desc.id && std::string(desc.id) == "gakuaudio");
		assert(desc.name && std::string(desc.name) == "GakuAudio");
		assert(desc.version && std::string(desc.version) == "0.2.0");
		assert(desc.activate != nullptr && desc.shutdown != nullptr);

		auto queryMetaFn = reinterpret_cast<FnGakuPlugin_QueryMetadata>(GetProcAddress(mod, "GakuPlugin_QueryMetadata"));
		assert(queryMetaFn != nullptr);
		GakuPluginMetadataV1 meta{};
		assert(queryMetaFn(999u, sizeof(meta), &meta) == GAKU_E_VERSION);
		assert(queryMetaFn(GAKU_METADATA_ABI_VERSION, sizeof(meta), nullptr) == GAKU_E_INVALID_ARGUMENT);
		assert(queryMetaFn(GAKU_METADATA_ABI_VERSION, GAKU_METADATA_V1_BASE_SIZE - 1u, &meta) == GAKU_E_SIZE);
		assert(queryMetaFn(GAKU_METADATA_ABI_VERSION, GAKU_METADATA_V1_BASE_SIZE, &meta) == GAKU_OK);
		assert(meta.structSize == GAKU_METADATA_V1_BASE_SIZE);
		meta = {};
		assert(queryMetaFn(GAKU_METADATA_ABI_VERSION, sizeof(meta), &meta) == GAKU_OK);

		assert(meta.abiVersion == GAKU_METADATA_ABI_VERSION);
		assert(meta.structSize == sizeof(GakuPluginMetadataV1));
		assert(meta.originalAuthor && std::string(meta.originalAuthor) == "crested-ezios");
		assert(meta.maintainerCount == 0u && meta.maintainers == nullptr);
		assert(meta.reserved0 == 0u);
		assert(meta.subVersion && std::string(meta.subVersion).empty());
		assert(meta.releaseChannel && std::string(meta.releaseChannel) == "stable");
		assert(meta.summary &&
			std::string(meta.summary) == "Native multi-format audio decoder, spatial DSP graph, and offline WAV renderer for GakuLoader.");
		assert(meta.localizedSummaryCount == 4u && meta.localizedSummaries != nullptr);
		assert(meta.reserved1 == 0u);
		const char* expectedLangs[] = {"en", "zh-Hans", "zh-Hant", "ja"};
		for (uint32_t i = 0; i < 4u; ++i)
		{
			assert(meta.localizedSummaries[i].languageTag &&
				std::string(meta.localizedSummaries[i].languageTag) == expectedLangs[i]);
			assert(meta.localizedSummaries[i].text && meta.localizedSummaries[i].text[0] != '\0');
		}
		assert(std::string(meta.localizedSummaries[0].text) == std::string(meta.summary));
		assert(meta.repositoryUrl && std::string(meta.repositoryUrl) == "https://github.com/crested-ezios/GakuAudio");
		assert(meta.releaseUrl && std::string(meta.releaseUrl) == "https://github.com/crested-ezios/GakuAudio/releases");
		assert(meta.issuesUrl && std::string(meta.issuesUrl) == "https://github.com/crested-ezios/GakuAudio/issues");
		assert(meta.license && std::string(meta.license) == "MIT");
		assert(meta.minLoaderVersion && std::string(meta.minLoaderVersion) == "1.1.0");
		assert(meta.dependencyCount == 0u && meta.dependencies == nullptr && meta.reserved2 == 0u);
		assert(meta.auxiliaryDllCount == 0u && meta.auxiliaryDlls == nullptr && meta.reserved3 == 0u);

		FreeLibrary(mod);
		std::printf("GakuAudio DLL ABI & metadata tests passed!\n");
	}
}

int main()
{
	// 1. Metadata & cover parsing tests
	{
		const auto wavExt = MakeTestWavPcm16(48000, 2, 1.0, 440.0, true);
		const auto mWav = GakuAudioMeta::ProbeBytes(wavExt, ".wav");
		assert(mWav.valid);
		assert(mWav.codec == "wav");
		assert(mWav.sampleRate == 48000 && mWav.channels == 2);
		assert(std::fabs(mWav.durationSeconds - 1.0) < 0.01);

		const std::vector<uint8_t> fakePng = {0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A, 1, 2, 3, 4};
		const auto mp3 = MakeSyntheticId3v2Mp3("Campus Anthem", "Saki Hanami", fakePng);
		const auto mMp3 = GakuAudioMeta::ProbeBytes(mp3, ".mp3");
		assert(mMp3.valid);
		assert(mMp3.codec == "mp3");
		assert(mMp3.sampleRate == 44100 && mMp3.channels == 2);
		assert(mMp3.title == "Campus Anthem");
		assert(mMp3.artist == "Saki Hanami");
		assert(mMp3.coverMime == "image/png");
		assert(mMp3.coverBytes == fakePng);
		assert(mMp3.durationSeconds > 0.2 && mMp3.durationSeconds < 0.4);

		const std::vector<uint8_t> fakeJpg = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 'J','F','I','F'};
		const auto flac = MakeSyntheticFlac(48000, 48000 * 3, "Hoshikuzu", "Temari", fakeJpg);
		const auto mFlac = GakuAudioMeta::ProbeBytes(flac, ".flac");
		assert(mFlac.valid);
		assert(mFlac.codec == "flac");
		assert(mFlac.sampleRate == 48000 && mFlac.channels == 2);
		assert(std::fabs(mFlac.durationSeconds - 3.0) < 0.01);
		assert(mFlac.title == "Hoshikuzu");
		assert(mFlac.artist == "Temari");
		assert(mFlac.coverMime == "image/jpeg");
		assert(mFlac.coverBytes == fakeJpg);

		assert(GakuAudioMeta::IsNetworkPath("https://example.com/song.mp3"));
		assert(GakuAudioMeta::IsNetworkPath("\\\\server\\share\\song.flac"));
		assert(!GakuAudioMeta::IsNetworkPath("D:\\Music\\song.flac"));
	}

	// 2. DSP presets, bass boost, reverb tail, limiter & smooth crossfade
	{
		constexpr uint32_t sr = 48000;
		constexpr size_t frames = 48000;
		std::vector<float> sine60(frames * 2, 0.0f);
		for (size_t i = 0; i < frames; ++i)
		{
			const float s = 0.25f * std::sinf(static_cast<float>(2.0 * GakuAudio::kPi * 60.0 * i / sr));
			sine60[i * 2] = s;
			sine60[i * 2 + 1] = s;
		}
		std::vector<float> outOff(frames * 2, 0.0f), outBass(frames * 2, 0.0f);

		GakuAudio::DspProcessor dsp;
		dsp.Init(sr, GakuAudio::FindPresetIndex("off"));
		dsp.ProcessStereo(sine60.data(), outOff.data(), frames);
		assert(std::fabs(outOff[1000] - sine60[1000]) < 1e-5f);

		dsp.Init(sr, GakuAudio::FindPresetIndex("bass"));
		dsp.ProcessStereo(sine60.data(), outBass.data(), frames);
		const double rmsOff = ComputeRms(outOff);
		const double rmsBass = ComputeRms(outBass);
		assert(rmsBass > rmsOff * 1.45); // significant 60Hz bass gain even after headroom trim
		for (float v : outBass) assert(std::fabs(v) <= 0.98f);

		// Impulse response reverb tail test for live, livehouse, concert_hall
		for (const char* presetId : {"live", "livehouse", "concert_hall"})
		{
			GakuAudio::DspProcessor revDsp;
			revDsp.Init(sr, GakuAudio::FindPresetIndex(presetId));
			std::vector<float> imp(48000 * 2, 0.0f), revOut(48000 * 2, 0.0f);
			imp[0] = 0.9f; imp[1] = 0.9f;
			revDsp.ProcessStereo(imp.data(), revOut.data(), 48000);
			double dirEnergy = 0.0;
			for (size_t i = 0; i < 200; ++i)
				dirEnergy += static_cast<double>(revOut[i * 2]) * revOut[i * 2];
			double tailEnergy = 0.0;
			double dotLR = 0.0, normL = 0.0, normR = 0.0;
			for (size_t i = 4800; i < 40000; ++i)
			{
				const double l = revOut[i * 2];
				const double r = revOut[i * 2 + 1];
				tailEnergy += l * l;
				dotLR += l * r;
				normL += l * l;
				normR += r * r;
			}
			assert(tailEnergy > 1e-4);
			// Ensure reverb never overwhelms direct sound (Late/Dir <= -8 dB)
			assert(tailEnergy < dirEnergy * 0.16);
			const double tailCorr = dotLR / std::sqrt((std::max)(1e-18, normL * normR));
			if (std::string_view(presetId) == "livehouse")
				assert(tailCorr > 0.25); // Coherent small/medium club room
			if (std::string_view(presetId) == "concert_hall")
				assert(std::fabs(tailCorr) < 0.25); // Decorrelated wide hall
		}

		// Vocal clarity & bass preservation + Bass mid-preservation check
		{
			std::vector<float> sine3500(frames * 2, 0.0f);
			std::vector<float> sine2000(frames * 2, 0.0f);
			for (size_t i = 0; i < frames; ++i)
			{
				const float s35 = 0.2f * std::sinf(static_cast<float>(2.0 * GakuAudio::kPi * 3500.0 * i / sr));
				const float s20 = 0.2f * std::sinf(static_cast<float>(2.0 * GakuAudio::kPi * 2000.0 * i / sr));
				sine3500[i * 2] = sine3500[i * 2 + 1] = s35;
				sine2000[i * 2] = sine2000[i * 2 + 1] = s20;
			}
			std::vector<float> outVocal60(frames * 2), outVocal3500(frames * 2), outBass2000(frames * 2);
			GakuAudio::DspProcessor vocalDsp, bassDsp;
			vocalDsp.Init(sr, GakuAudio::FindPresetIndex("vocal"));
			vocalDsp.ProcessStereo(sine60.data(), outVocal60.data(), frames);
			vocalDsp.Init(sr, GakuAudio::FindPresetIndex("vocal"));
			vocalDsp.ProcessStereo(sine3500.data(), outVocal3500.data(), frames);
			assert(ComputeRms(outVocal60) >= rmsOff * 0.85); // no bass cut
			assert(ComputeRms(outVocal3500) >= ComputeRms(sine3500) * 1.5); // clear vocal presence

			bassDsp.Init(sr, GakuAudio::FindPresetIndex("bass"));
			bassDsp.ProcessStereo(sine2000.data(), outBass2000.data(), frames);
			const double ratio2k = ComputeRms(outBass2000) / ComputeRms(sine2000);
			assert(ratio2k > 0.82 && ratio2k < 1.18); // mids stay neutral
		}

		// RequestReset clears FDN reverb tail cleanly
		{
			GakuAudio::DspProcessor rstDsp;
			rstDsp.Init(sr, GakuAudio::FindPresetIndex("livehouse"));
			std::vector<float> imp(4096 * 2, 0.0f), out(4096 * 2, 0.0f);
			imp[0] = 0.9f; imp[1] = 0.9f;
			rstDsp.ProcessStereo(imp.data(), out.data(), 4096);
			rstDsp.RequestReset();
			std::vector<float> silence(4096 * 2, 0.0f), after(4096 * 2, 0.0f);
			rstDsp.ProcessStereo(silence.data(), after.data(), 4096);
			assert(ComputeRms(after) < 1e-6);
		}

		// Crossfade discontinuity check
		GakuAudio::DspProcessor xfDsp;
		xfDsp.Init(sr, GakuAudio::FindPresetIndex("off"));
		std::vector<float> buf(2048 * 2);
		xfDsp.ProcessStereo(sine60.data(), buf.data(), 1024);
		xfDsp.RequestPresetById("live");
		xfDsp.ProcessStereo(sine60.data() + 2048, buf.data() + 2048, 1024);
		for (size_t i = 1; i < 2048; ++i)
		{
			const float diff = std::fabs(buf[i * 2] - buf[(i - 1) * 2]);
			assert(diff < 0.08f);
		}
	}

	// 3. Offline WAV rendering via AudioEngine
	{
		const auto tempDir = std::filesystem::temp_directory_path() / "gakuaudio_offline_test";
		std::filesystem::create_directories(tempDir);
		const auto inWav = tempDir / "input.wav";
		const auto outWav = tempDir / "rendered.wav";
		{
			const auto wavBytes = MakeTestWavPcm16(44100, 2, 1.5, 523.25, false);
			std::ofstream f(inWav, std::ios::binary | std::ios::trunc);
			f.write(reinterpret_cast<const char*>(wavBytes.data()), static_cast<std::streamsize>(wavBytes.size()));
		}

		GakuAudio::AudioEngine engine;
		assert(engine.GetPresetCount() == 6);
		for (uint32_t i = 0; i < engine.GetPresetCount(); ++i)
		{
			GakuAudioEffectPresetV1 preset{};
			preset.abiVersion = GAKU_AUDIO_VERSION;
			preset.structSize = sizeof(preset);
			assert(engine.GetPreset(i, &preset) == GAKU_OK);
			assert(std::string(preset.id) != "surround_3d");
			assert(std::string(preset.id) != "acg");
		}
		assert(engine.SetActivePreset("livehouse") == GAKU_OK);
		assert(engine.SetActivePreset("surround_3d") == GAKU_E_INVALID_ARGUMENT);
		assert(engine.SetActivePreset("acg") == GAKU_E_INVALID_ARGUMENT);
		assert(GakuAudio::FindPresetIndex("surround_3d") == 0);
		assert(GakuAudio::FindPresetIndex("acg") == 0);
		char activeId[64]{};
		assert(engine.GetActivePreset(activeId, sizeof(activeId)) == GAKU_OK);
		assert(std::string(activeId) == "livehouse");

		auto toUtf8 = [](const std::filesystem::path& p)
		{
			const auto u8 = p.u8string();
			return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
		};

		GakuAudioMetadataV1 probed{};
		probed.structSize = sizeof(probed);
		const std::string inPathUtf8 = toUtf8(inWav);
		const std::string outPathUtf8 = toUtf8(outWav);
		assert(engine.ProbeFile(inPathUtf8.c_str(), &probed) == GAKU_OK);
		assert(probed.valid == 1 && probed.sampleRate == 44100 && std::fabs(probed.durationSeconds - 1.5) < 0.02);

		GakuAudioOfflineRenderRequestV1 req{};
		req.abiVersion = GAKU_AUDIO_VERSION;
		req.structSize = sizeof(req);
		req.inputPathUtf8 = inPathUtf8.c_str();
		req.outputWavPathUtf8 = outPathUtf8.c_str();
		req.effectPresetId = "live";
		req.trimOffsetSeconds = 0.25;
		req.timelineDurationSeconds = 2.0;
		req.audioSpeed = 1.0f;
		req.playbackSpeed = 1.0f;
		req.volume = 0.8f;
		req.targetSampleRate = 48000;
		char err[256]{};
		assert(engine.RenderOfflineWav(&req, err, sizeof(err)) == GAKU_OK);

		const auto renderedMeta = GakuAudioMeta::ProbeFilePath(outWav);
		assert(renderedMeta.valid);
		assert(renderedMeta.sampleRate == 48000 && renderedMeta.channels == 2);
		assert(std::fabs(renderedMeta.durationSeconds - 2.0) < 0.02);

		std::error_code ec;
		std::filesystem::remove_all(tempDir, ec);
	}

	// 4. Compiled plugin DLL ABI & metadata validation
	TestPluginDllAbiAndMetadata();

	std::printf("GakuAudio tests passed!\n");
	return 0;
}
