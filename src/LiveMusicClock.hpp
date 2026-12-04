// SPDX-License-Identifier: MIT
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../include/GakuLiveMusicClock.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <span>
#include <type_traits>

namespace GakuAudio
{
	class LiveMusicClock
	{
	public:
		GakuStatus Observe(const GakuRuntimeService& runtime, GakuLiveMusicClockObservationV1* output)
		{
			if (!EnsureExports(runtime) || (!live_.ready && !ResolveLive()))
				return GAKU_E_UNAVAILABLE;

			// DMM 2026-11-08 dump: CampusLiveBinder.BindAudio binds the BGM track to
			// Live3DPresenter._bgmSource. The clip belongs to the timeline asset.
			int inactive = 0; // FindObjectsInactive.Exclude
			int sortMode = 0; // FindObjectsSortMode.None
			void* args[]{TypeObject(live_.presenter), &inactive, &sortMode};
			if (!args[0]) return GAKU_E_UNAVAILABLE;

			GakuLiveMusicClockObservationV1 observed{};
			for (void* presenter : Refs(Call(live_.findPresenters, nullptr, args), 16))
			{
				GakuLiveMusicClockObservationV1 sample{};
				if (!Is(live_.presenter, presenter) || !SampleLive(presenter, sample)) continue;
				if (observed.source) return GAKU_E_UNAVAILABLE;
				observed = sample;
			}
			if (!observed.source) return GAKU_E_UNAVAILABLE;
			*output = observed;
			return GAKU_OK;
		}

		GakuStatus ObserveCriPlayback(const GakuRuntimeService& runtime, uint32_t playbackId,
			GakuLiveMusicClockObservationV1* output)
		{
			if (playbackId == UINT32_MAX || !EnsureExports(runtime) || (!cri_.ready && !ResolveCri()))
				return GAKU_E_UNAVAILABLE;

			// DMM 2026-11-08 dump: CriAtomExPlayback.GetTimeSyncedWithAudio invokes
			// criAtomExPlayback_GetTimeSyncedWithAudio with the playback's uint ID.
			// CampusSoundPlayer.GetTimeMs uses the distinct CRI sequence clock.
			void* args[]{&playbackId};
			constexpr int32_t criPlaying = 2;
			if (Read<int32_t>(cri_.getStatus, nullptr, args) != criPlaying)
				return GAKU_E_UNAVAILABLE;
			const auto ms = Read<int64_t>(cri_.getAudioTime, nullptr, args);
			const auto paused = Read<bool>(cri_.isPaused, nullptr, args);
			if (!ms || *ms < 0 || !paused || Read<int32_t>(cri_.getStatus, nullptr, args) != criPlaying)
				return GAKU_E_UNAVAILABLE;

			*output = {GAKU_LIVE_MUSIC_CLOCK_VERSION, sizeof(*output), GAKU_LIVE_MUSIC_CRI,
				*paused ? 0u : 1u, playbackId, static_cast<double>(*ms) / 1000.0, 0.0};
			return GAKU_OK;
		}

	private:
		struct Klass;
		struct Type;
		struct Assembly;
		struct Image;
		struct Method;
		struct Field;

		struct Il2Cpp
		{
			void* (*getDomain)(){};
			const Assembly* (*openAssembly)(void*, const char*){};
			const Image* (*getImage)(const Assembly*){};
			Klass* (*findClass)(const Image*, const char*, const char*){};
			const Method* (*findMethod)(Klass*, const char*, int){};
			Field* (*findField)(Klass*, const char*){};
			void* (*getFieldObject)(Field*, void*){};
			const Type* (*getType)(Klass*){};
			void* (*getTypeObject)(const Type*){};
			Klass* (*getObjectClass)(void*){};
			bool (*isAssignable)(Klass*, Klass*){};
			bool (*isValueType)(Klass*){};
			Klass* (*getElementClass)(Klass*){};
			int (*getRank)(Klass*){};
			int32_t (*getValueSize)(Klass*, uint32_t*){};
			void* (*invoke)(const Method*, void*, void**, void**){};
			void* (*unbox)(void*){};
			uintptr_t (*getArrayLength)(void*){};
			uint32_t (*getArrayHeaderSize)(){};
		} api_;

		struct LiveBindings
		{
			Klass* presenter{};
			Klass* controllerClass{};
			Klass* sourceClass{};
			Klass* director{};
			Klass* graphClass{};
			Klass* timeline{};
			Klass* audioTrack{};
			Klass* audioAsset{};
			Field* controller{};
			Field* bgmSource{};
			const Method* findPresenters{};
			const Method* isObjectAlive{};
			const Method* getInstanceId{};
			const Method* getMaster{};
			const Method* getControlDirectors{};
			const Method* getDirectorTime{};
			const Method* getDirectorState{};
			const Method* getGraph{};
			const Method* isGraphValid{};
			const Method* getAsset{};
			const Method* getBinding{};
			const Method* getTrackCount{};
			const Method* getTrack{};
			const Method* getClips{};
			const Method* getClipStart{};
			const Method* getClipEnd{};
			const Method* getClipAsset{};
			const Method* getAudioClip{};
			const Method* toClipTime{};
			bool ready{};
		} live_;

		struct CriBindings
		{
			const Method* getStatus{};
			const Method* getAudioTime{};
			const Method* isPaused{};
			bool ready{};
		} cri_;

		bool EnsureExports(const GakuRuntimeService& runtime)
		{
			if (exportsReady_) return true;
			const auto module = runtime.getGameAssembly ? static_cast<HMODULE>(runtime.getGameAssembly()) : nullptr;
			if (!module) return false;
			const auto resolve = [module](auto& fn, const char* name) {
				fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(GetProcAddress(module, name));
				return fn != nullptr;
			};
			exportsReady_ =
				resolve(api_.getDomain, "il2cpp_domain_get") &&
				resolve(api_.openAssembly, "il2cpp_domain_assembly_open") &&
				resolve(api_.getImage, "il2cpp_assembly_get_image") &&
				resolve(api_.findClass, "il2cpp_class_from_name") &&
				resolve(api_.findMethod, "il2cpp_class_get_method_from_name") &&
				resolve(api_.findField, "il2cpp_class_get_field_from_name") &&
				resolve(api_.getFieldObject, "il2cpp_field_get_value_object") &&
				resolve(api_.getType, "il2cpp_class_get_type") &&
				resolve(api_.getTypeObject, "il2cpp_type_get_object") &&
				resolve(api_.getObjectClass, "il2cpp_object_get_class") &&
				resolve(api_.isAssignable, "il2cpp_class_is_assignable_from") &&
				resolve(api_.isValueType, "il2cpp_class_is_valuetype") &&
				resolve(api_.getElementClass, "il2cpp_class_get_element_class") &&
				resolve(api_.getRank, "il2cpp_class_get_rank") &&
				resolve(api_.getValueSize, "il2cpp_class_value_size") &&
				resolve(api_.invoke, "il2cpp_runtime_invoke") &&
				resolve(api_.unbox, "il2cpp_object_unbox") &&
				resolve(api_.getArrayLength, "il2cpp_array_length") &&
				resolve(api_.getArrayHeaderSize, "il2cpp_array_object_header_size");
			return exportsReady_;
		}

		bool ResolveLive()
		{
			const auto* core = OpenImage("UnityEngine.CoreModule.dll");
			const auto* game = OpenImage("Assembly-CSharp.dll");
			const auto* campus = OpenImage("campus-submodule.Runtime.dll");
			const auto* vl = OpenImage("vl-unity.Runtime.dll");
			const auto* director = OpenImage("UnityEngine.DirectorModule.dll");
			const auto* timeline = OpenImage("Unity.Timeline.dll");
			const auto* audio = OpenImage("UnityEngine.AudioModule.dll");
			if (!core || !game || !campus || !vl || !director || !timeline || !audio) return false;

			const auto object = api_.findClass(core, "UnityEngine", "Object");
			const auto timelineController = api_.findClass(vl, "VL.Timeline", "VLTimelineController");
			const auto track = api_.findClass(timeline, "UnityEngine.Timeline", "TrackAsset");
			const auto clip = api_.findClass(timeline, "UnityEngine.Timeline", "TimelineClip");
			live_.presenter = api_.findClass(game, "Campus.Live", "Live3DPresenter");
			live_.controllerClass = api_.findClass(campus, "Campus.Common.Live", "CampusLiveTimelineController");
			live_.sourceClass = api_.findClass(audio, "UnityEngine", "AudioSource");
			live_.director = api_.findClass(director, "UnityEngine.Playables", "PlayableDirector");
			live_.graphClass = api_.findClass(core, "UnityEngine.Playables", "PlayableGraph");
			live_.timeline = api_.findClass(timeline, "UnityEngine.Timeline", "TimelineAsset");
			live_.audioTrack = api_.findClass(timeline, "UnityEngine.Timeline", "AudioTrack");
			live_.audioAsset = api_.findClass(timeline, "UnityEngine.Timeline", "AudioPlayableAsset");
			if (!object || !timelineController || !track || !clip || !live_.presenter ||
				!live_.controllerClass || !live_.sourceClass || !live_.director || !live_.graphClass || !live_.timeline ||
				!live_.audioTrack || !live_.audioAsset)
				return false;

			live_.ready =
				(live_.controller = api_.findField(live_.presenter, "_controller")) &&
				(live_.bgmSource = api_.findField(live_.presenter, "_bgmSource")) &&
				(live_.findPresenters = api_.findMethod(object, "FindObjectsByType", 3)) &&
				(live_.isObjectAlive = api_.findMethod(object, "op_Implicit", 1)) &&
				(live_.getInstanceId = api_.findMethod(object, "GetInstanceID", 0)) &&
				(live_.getMaster = api_.findMethod(timelineController, "get_master", 0)) &&
				(live_.getControlDirectors = api_.findMethod(live_.controllerClass, "get_ControlDirectors", 0)) &&
				(live_.getDirectorTime = api_.findMethod(live_.director, "get_time", 0)) &&
				(live_.getDirectorState = api_.findMethod(live_.director, "get_state", 0)) &&
				(live_.getGraph = api_.findMethod(live_.director, "get_playableGraph", 0)) &&
				(live_.isGraphValid = api_.findMethod(live_.graphClass, "IsValid", 0)) &&
				(live_.getAsset = api_.findMethod(live_.director, "get_playableAsset", 0)) &&
				(live_.getBinding = api_.findMethod(live_.director, "GetGenericBinding", 1)) &&
				(live_.getTrackCount = api_.findMethod(live_.timeline, "get_outputTrackCount", 0)) &&
				(live_.getTrack = api_.findMethod(live_.timeline, "GetOutputTrack", 1)) &&
				(live_.getClips = api_.findMethod(track, "get_clips", 0)) &&
				(live_.getClipStart = api_.findMethod(clip, "get_start", 0)) &&
				(live_.getClipEnd = api_.findMethod(clip, "get_end", 0)) &&
				(live_.getClipAsset = api_.findMethod(clip, "get_asset", 0)) &&
				(live_.getAudioClip = api_.findMethod(live_.audioAsset, "get_clip", 0)) &&
				(live_.toClipTime = api_.findMethod(clip, "ToLocalTime", 1));
			return live_.ready;
		}

		bool ResolveCri()
		{
			const auto* image = OpenImage("CriMw.CriWare.Runtime.dll");
			const auto playback = image ? api_.findClass(image, "CriWare", "CriAtomExPlayback") : nullptr;
			cri_.ready = playback &&
				(cri_.getStatus = api_.findMethod(playback, "criAtomExPlayback_GetStatus", 1)) &&
				(cri_.getAudioTime = api_.findMethod(playback, "criAtomExPlayback_GetTimeSyncedWithAudio", 1)) &&
				(cri_.isPaused = api_.findMethod(playback, "criAtomExPlayback_IsPaused", 1));
			return cri_.ready;
		}

		const Image* OpenImage(const char* name) const
		{
			void* domain = api_.getDomain();
			const auto* assembly = domain ? api_.openAssembly(domain, name) : nullptr;
			return assembly ? api_.getImage(assembly) : nullptr;
		}

		void* TypeObject(Klass* klass) const
		{
			const auto* type = api_.getType(klass);
			return type ? api_.getTypeObject(type) : nullptr;
		}

		void* Call(const Method* method, void* self, void** args = nullptr) const
		{
			void* exception = nullptr;
			void* result = api_.invoke(method, self, args, &exception);
			return exception ? nullptr : result;
		}

		template <typename T>
		std::optional<T> Read(const Method* method, void* self, void** args = nullptr) const
		{
			void* boxed = Call(method, self, args);
			auto* klass = boxed ? api_.getObjectClass(boxed) : nullptr;
			uint32_t alignment{};
			if (!klass || !api_.isValueType(klass) ||
				api_.getValueSize(klass, &alignment) != static_cast<int32_t>(sizeof(T)))
				return std::nullopt;
			const void* raw = api_.unbox(boxed);
			if (!raw) return std::nullopt;
			T value{};
			std::memcpy(&value, raw, sizeof(value));
			return value;
		}

		bool Is(Klass* type, void* object) const
		{
			return object && api_.isAssignable(type, api_.getObjectClass(object));
		}

		bool IsAlive(void* object) const
		{
			void* args[]{object};
			return object && Read<bool>(live_.isObjectAlive, nullptr, args).value_or(false);
		}

		std::span<void*> Refs(void* array, size_t limit) const
		{
			auto* klass = array ? api_.getObjectClass(array) : nullptr;
			if (!klass || api_.getRank(klass) != 1) return {};
			auto* element = api_.getElementClass(klass);
			if (!element || api_.isValueType(element)) return {};
			const auto length = api_.getArrayLength(array);
			if (length > limit) return {};
			auto* data = reinterpret_cast<void**>(static_cast<char*>(array) + api_.getArrayHeaderSize());
			return {data, length};
		}

		bool HasGraph(void* director) const
		{
			void* graph = Call(live_.getGraph, director);
			void* value = Is(live_.graphClass, graph) ? api_.unbox(graph) : nullptr;
			return value && Read<bool>(live_.isGraphValid, value).value_or(false);
		}

		bool SampleLive(void* presenter, GakuLiveMusicClockObservationV1& sample) const
		{
			void* controller = api_.getFieldObject(live_.controller, presenter);
			void* source = api_.getFieldObject(live_.bgmSource, presenter);
			if (!Is(live_.controllerClass, controller) || !IsAlive(controller) ||
				!Is(live_.sourceClass, source) || !IsAlive(source)) return false;
			void* master = Call(live_.getMaster, controller);
			if (!Is(live_.director, master) || !IsAlive(master)) return false;

			// A stopped director can still have an asset and a remembered time.
			if (!HasGraph(master)) return false;

			const auto state = Read<int32_t>(live_.getDirectorState, master);
			const auto masterTime = Read<double>(live_.getDirectorTime, master);
			if (!state || !masterTime || !std::isfinite(*masterTime) || *masterTime < 0.0) return false;
			if (!SampleDirector(master, source, sample)) return false;
			for (void* director : Refs(Call(live_.getControlDirectors, controller), 64))
			{
				if (director == master || !Is(live_.director, director) || !IsAlive(director) || !HasGraph(director))
					continue;
				if (!SampleDirector(director, source, sample)) return false;
			}
			if (!sample.source) return false;
			sample.timelineSeconds = *masterTime;
			sample.playing = *state == 1 ? 1u : 0u; // UnityEngine.Playables.PlayState.Playing
			return true;
		}

		bool SampleDirector(void* director, void* source, GakuLiveMusicClockObservationV1& sample) const
		{
			void* timeline = Call(live_.getAsset, director);
			if (!Is(live_.timeline, timeline)) return true;
			const auto time = Read<double>(live_.getDirectorTime, director);
			const auto trackCount = Read<int32_t>(live_.getTrackCount, timeline);
			if (!time || !std::isfinite(*time) || !trackCount || *trackCount < 0 || *trackCount > 256)
				return false;

			// DMM 2026-11-08 dump: CampusLiveBinder.ReplaceBGM sets the BGM
			// AudioPlayableAsset's clip. TimelineClip.ToLocalTime includes clip-in
			// and speed. Compare bindings so unrelated scene audio is excluded.
			for (int32_t index = 0; index < *trackCount; ++index)
			{
				void* trackArgs[]{&index};
				void* track = Call(live_.getTrack, timeline, trackArgs);
				if (!Is(live_.audioTrack, track)) continue;
				void* bindingArgs[]{track};
				if (Call(live_.getBinding, director, bindingArgs) != source) continue;
				for (void* clip : Refs(Call(live_.getClips, track), 64))
				{
					if (!clip) continue;
					const auto start = Read<double>(live_.getClipStart, clip);
					const auto end = Read<double>(live_.getClipEnd, clip);
					if (!start || !end || !std::isfinite(*start) || !std::isfinite(*end) ||
						*time < *start || *time >= *end)
						continue;
					void* asset = Call(live_.getClipAsset, clip);
					if (!Is(live_.audioAsset, asset) || sample.source) return false;
					void* audioClip = Call(live_.getAudioClip, asset);
					if (!IsAlive(audioClip)) return false;
					double directorTime = *time;
					void* timeArgs[]{&directorTime};
					const auto position = Read<double>(live_.toClipTime, clip, timeArgs);
					const auto directorId = Read<int32_t>(live_.getInstanceId, director);
					const auto clipId = Read<int32_t>(live_.getInstanceId, audioClip);
					if (!position || !std::isfinite(*position) || *position < 0.0 || !directorId || !clipId)
						return false;
					const auto sourceId = (static_cast<uint64_t>(static_cast<uint32_t>(*directorId)) << 32) |
						static_cast<uint32_t>(*clipId);
					sample = {GAKU_LIVE_MUSIC_CLOCK_VERSION, sizeof(sample), GAKU_LIVE_MUSIC_UNITY_TIMELINE,
						0u, sourceId, *position, 0.0};
				}
			}
			return true;
		}

		bool exportsReady_{};
	};
}
