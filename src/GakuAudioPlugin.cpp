// SPDX-License-Identifier: MIT
#include "../include/GakuPlugin.h"
#include "../include/GakuPluginMetadata.h"
#include "../include/GakuPaths.hpp"
#include "../include/GakuAudio.h"
#include "GakuAudioEngine.hpp"
#include "LiveMusicClock.hpp"

#include <filesystem>
#include <iterator>
#include <memory>

namespace
{
	const GakuPluginLocalizedTextV1 kPluginLocalizedSummaries[] = {
		{"en", "Native multi-format audio decoder, spatial DSP graph, and offline WAV renderer for GakuLoader."},
		{"zh-Hans", "面向 GakuLoader 的原生多格式音频解码器、空间 DSP 处理图与离线 WAV 渲染插件。"},
		{"zh-Hant", "面向 GakuLoader 的原生多格式音訊解碼器、空間 DSP 處理圖與離線 WAV 渲染外掛。"},
		{"ja", "GakuLoader 向けのネイティブ多形式オーディオデコーダー、空間 DSP グラフおよびオフライン WAV レンダラープラグイン。"},
	};
	struct PluginContext
	{
		GakuHostApi host{};
		GakuLogService log{};
		GakuRuntimeService runtime{};
		GakuMainThreadService mainThread{};
		GakuPathsV1 paths{};
		GakuAudio::AudioEngine engine;
		GakuAudio::LiveMusicClock liveMusicClock;
		GakuAudioServiceV1 service{};
	};

	GakuStatus ApiOpenAndPlay(void* ctx, const char* pathUtf8, double startSeconds)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.OpenAndPlay(pathUtf8, startSeconds) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiPause(void* ctx)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.Pause() : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiResumeAt(void* ctx, double seconds)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.ResumeAt(seconds) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiSeek(void* ctx, double seconds, uint32_t whilePlaying)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.Seek(seconds, whilePlaying != 0) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiStop(void* ctx)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.Stop() : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiObserve(void* ctx, GakuAudioObservationV1* output)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.Observe(output) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiSetVolume(void* ctx, float volume)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.SetVolume(volume) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiSetPlaybackRate(void* ctx, float rate)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.SetPlaybackRate(rate) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiProbeFile(void* ctx, const char* pathUtf8, GakuAudioMetadataV1* output)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.ProbeFile(pathUtf8, output) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiExtractCover(void* ctx, const char* pathUtf8, void* outBuffer, uint32_t bufferCapacity,
		uint32_t* outBytes, char* outMime32)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.ExtractCover(
			pathUtf8, outBuffer, bufferCapacity, outBytes, outMime32) : GAKU_E_INVALID_ARGUMENT;
	}
	uint32_t ApiGetPresetCount(void* ctx)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.GetPresetCount() : 0u;
	}
	GakuStatus ApiGetPreset(void* ctx, uint32_t index, GakuAudioEffectPresetV1* output)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.GetPreset(index, output) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiGetActivePreset(void* ctx, char* outId, uint32_t capacity)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.GetActivePreset(outId, capacity) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiSetActivePreset(void* ctx, const char* presetId)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.SetActivePreset(presetId) : GAKU_E_INVALID_ARGUMENT;
	}
	GakuStatus ApiRenderOfflineWav(void* ctx, const GakuAudioOfflineRenderRequestV1* request,
		char* errorBuffer, uint32_t errorCapacity)
	{
		return ctx ? static_cast<PluginContext*>(ctx)->engine.RenderOfflineWav(request, errorBuffer, errorCapacity) : GAKU_E_INVALID_ARGUMENT;
	}

	GakuStatus ValidateLiveMusicRequest(const PluginContext* ctx, const GakuLiveMusicClockObservationV1* output)
	{
		if (!ctx || !output) return GAKU_E_INVALID_ARGUMENT;
		if (output->abiVersion != GAKU_LIVE_MUSIC_CLOCK_VERSION) return GAKU_E_VERSION;
		if (output->structSize < sizeof(*output)) return GAKU_E_SIZE;
		if (!ctx->mainThread.isMainThread || !ctx->mainThread.isMainThread(ctx->mainThread.context))
			return GAKU_E_UNAVAILABLE;
		return GAKU_OK;
	}

	GakuStatus ApiObserveLiveMusic(void* context, GakuLiveMusicClockObservationV1* output)
	{
		auto* ctx = static_cast<PluginContext*>(context);
		const auto status = ValidateLiveMusicRequest(ctx, output);
		return status == GAKU_OK ? ctx->liveMusicClock.Observe(ctx->runtime, output) : status;
	}

	GakuStatus ApiObserveCriPlayback(void* context, uint32_t playbackId, GakuLiveMusicClockObservationV1* output)
	{
		auto* ctx = static_cast<PluginContext*>(context);
		const auto status = ValidateLiveMusicRequest(ctx, output);
		return status == GAKU_OK ? ctx->liveMusicClock.ObserveCriPlayback(ctx->runtime, playbackId, output) : status;
	}

	GakuStatus ApiCaptureLiveMusicSource(void* context, GakuLiveMusicSourceReceiverV1 receive,
		void* userData, char* errorBuffer, uint32_t errorCapacity)
	{
		auto* ctx = static_cast<PluginContext*>(context);
		if (!ctx || !receive) return GAKU_E_INVALID_ARGUMENT;
		if (!ctx->mainThread.isMainThread || !ctx->mainThread.isMainThread(ctx->mainThread.context))
			return GAKU_E_UNAVAILABLE;
		const char* error = "";
		GakuStatus status;
		try
		{
			status = ctx->liveMusicClock.CaptureSource(ctx->runtime, receive, userData, error);
		}
		catch (...)
		{
			error = "GakuAudio could not read or retain the Live audio source.";
			status = GAKU_E_INTERNAL;
		}
		if (errorBuffer && errorCapacity != 0)
		{
			if (status == GAKU_OK) error = "";
			const size_t length = (std::min)(std::strlen(error), static_cast<size_t>(errorCapacity - 1));
			std::memcpy(errorBuffer, error, length);
			errorBuffer[length] = '\0';
		}
		return status;
	}

	GakuStatus Activate(const GakuHostApi* host, void** pluginState)
	{
		if (!host || !pluginState || host->abiVersion != GAKU_ABI_VERSION || host->structSize < sizeof(GakuHostApi) ||
		    !host->queryService || !host->registerService)
			return GAKU_E_INVALID_ARGUMENT;

		auto ctx = std::make_unique<PluginContext>();
		ctx->host = *host;
		host->queryService(host->hostContext, GAKU_SERVICE_LOG, GAKU_SERVICE_VERSION, sizeof(ctx->log), &ctx->log);
		host->queryService(host->hostContext, GAKU_SERVICE_RUNTIME, GAKU_SERVICE_VERSION, sizeof(ctx->runtime), &ctx->runtime);
		host->queryService(host->hostContext, GAKU_SERVICE_MAIN_THREAD, GAKU_SERVICE_VERSION,
			sizeof(ctx->mainThread), &ctx->mainThread);

		std::filesystem::path configRoot;
		if (GakuPaths::Query(host, ctx->paths) == GAKU_OK)
		{
			GakuPaths::GetRoot(ctx->paths, GAKU_PATH_CONFIGS, configRoot);
		}
		if (configRoot.empty() && ctx->runtime.localRoot && ctx->runtime.localRoot[0])
			configRoot = std::filesystem::path(ctx->runtime.localRoot) / L"Configs" / L"gakuaudio";
		if (!configRoot.empty())
			ctx->engine.SetConfigPath(configRoot / L"config.json");

		ctx->service.abiVersion = GAKU_AUDIO_VERSION;
		ctx->service.structSize = sizeof(GakuAudioServiceV1);
		ctx->service.context = ctx.get();
		ctx->service.openAndPlay = &ApiOpenAndPlay;
		ctx->service.pause = &ApiPause;
		ctx->service.resumeAt = &ApiResumeAt;
		ctx->service.seek = &ApiSeek;
		ctx->service.stop = &ApiStop;
		ctx->service.observe = &ApiObserve;
		ctx->service.setVolume = &ApiSetVolume;
		ctx->service.setPlaybackRate = &ApiSetPlaybackRate;
		ctx->service.probeFile = &ApiProbeFile;
		ctx->service.extractCover = &ApiExtractCover;
		ctx->service.getPresetCount = &ApiGetPresetCount;
		ctx->service.getPreset = &ApiGetPreset;
		ctx->service.getActivePreset = &ApiGetActivePreset;
		ctx->service.setActivePreset = &ApiSetActivePreset;
		ctx->service.renderOfflineWav = &ApiRenderOfflineWav;

		const GakuStatus reg = host->registerService(host->hostContext, GAKU_SERVICE_AUDIO_CORE,
			sizeof(GakuAudioServiceV1), &ctx->service);
		if (reg != GAKU_OK) return reg;

		if (ctx->log.write)
			ctx->log.write(ctx->log.context, GAKU_LOG_INFO, "[GakuAudio] activated; service gakuaudio.core/v1 registered.");

		const GakuLiveMusicClockServiceV1 liveMusicService{
			GAKU_LIVE_MUSIC_CLOCK_VERSION, sizeof(GakuLiveMusicClockServiceV1), ctx.get(),
			&ApiObserveLiveMusic, &ApiObserveCriPlayback};
		const auto liveReg = host->registerService(host->hostContext, GAKU_SERVICE_LIVE_MUSIC_CLOCK,
			sizeof(liveMusicService), &liveMusicService);
		if (ctx->log.write)
		{
			if (liveReg == GAKU_OK)
				ctx->log.write(ctx->log.context, GAKU_LOG_INFO,
					"[GakuAudio] service gakuaudio.live-music-clock/v1 registered.");
			else
				ctx->log.write(ctx->log.context, GAKU_LOG_WARNING,
					"[GakuAudio] Live music clock service registration failed.");
		}

		const GakuLiveMusicSourceServiceV1 sourceService{
			GAKU_LIVE_MUSIC_SOURCE_VERSION, sizeof(GakuLiveMusicSourceServiceV1), ctx.get(), &ApiCaptureLiveMusicSource};
		const auto sourceReg = host->registerService(host->hostContext, GAKU_SERVICE_LIVE_MUSIC_SOURCE,
			sizeof(sourceService), &sourceService);
		if (ctx->log.write)
			ctx->log.write(ctx->log.context, sourceReg == GAKU_OK ? GAKU_LOG_INFO : GAKU_LOG_WARNING,
				sourceReg == GAKU_OK ? "[GakuAudio] service gakuaudio.live-music-source/v1 registered."
				: "[GakuAudio] Live music source service registration failed.");

		*pluginState = ctx.release();
		return GAKU_OK;
	}

	void Shutdown(void* pluginState)
	{
		auto* ctx = static_cast<PluginContext*>(pluginState);
		if (!ctx) return;
		ctx->engine.Shutdown();
		delete ctx;
	}
}

extern "C" GAKU_PLUGIN_EXPORT GakuStatus GakuPlugin_Query(uint32_t requestedAbi, uint32_t outputSize, GakuPluginDescriptor* output)
{
	if (!output || requestedAbi != GAKU_ABI_VERSION) return GAKU_E_VERSION;
	if (outputSize < sizeof(GakuPluginDescriptor)) return GAKU_E_SIZE;
	GakuPluginDescriptor desc{};
	desc.abiVersion = GAKU_ABI_VERSION;
	desc.structSize = sizeof(GakuPluginDescriptor);
	desc.id = "gakuaudio";
	desc.name = "GakuAudio";
	desc.version = "0.2.0";
	desc.activate = &Activate;
	desc.shutdown = &Shutdown;
	*output = desc;
	return GAKU_OK;
}

extern "C" GAKU_PLUGIN_EXPORT GakuStatus GakuPlugin_QueryMetadata(
	uint32_t requestedAbi, uint32_t outputSize, GakuPluginMetadataV1* output)
{
	if (requestedAbi != GAKU_METADATA_ABI_VERSION) return GAKU_E_VERSION;
	if (!output) return GAKU_E_INVALID_ARGUMENT;
	if (outputSize < GAKU_METADATA_V1_BASE_SIZE) return GAKU_E_SIZE;

	GakuPluginMetadataV1 meta{};
	meta.abiVersion = GAKU_METADATA_ABI_VERSION;
	meta.structSize = (outputSize >= sizeof(GakuPluginMetadataV1))
		? static_cast<uint32_t>(sizeof(GakuPluginMetadataV1))
		: static_cast<uint32_t>(GAKU_METADATA_V1_BASE_SIZE);
	meta.originalAuthor = "crested-ezios";
	meta.maintainerCount = 0u;
	meta.maintainers = nullptr;
	meta.subVersion = "";
	meta.releaseChannel = "stable";
	meta.summary = "Native multi-format audio decoder, spatial DSP graph, and offline WAV renderer for GakuLoader.";
	meta.localizedSummaryCount = static_cast<uint32_t>(std::size(kPluginLocalizedSummaries));
	meta.localizedSummaries = kPluginLocalizedSummaries;
	meta.repositoryUrl = "https://github.com/crested-ezios/GakuAudio";
	meta.releaseUrl = "https://github.com/crested-ezios/GakuAudio/releases";
	meta.issuesUrl = "https://github.com/crested-ezios/GakuAudio/issues";
	meta.license = "MIT";
	meta.minLoaderVersion = "1.1.0";
	meta.dependencyCount = 0u;
	meta.dependencies = nullptr;
	meta.auxiliaryDllCount = 0u;
	meta.auxiliaryDlls = nullptr;
	std::memcpy(output, &meta, meta.structSize);
	return GAKU_OK;
}
