// SPDX-License-Identifier: MIT
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../include/GakuLiveMusicClock.h"

#include <cmath>
#include <algorithm>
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
			GakuLiveMusicClockObservationV1 observed{};
			for (void* presenter : FindPresenters())
			{
				GakuLiveMusicClockObservationV1 sample{};
				if (!SampleLive(presenter, sample)) continue;
				if (observed.source) return GAKU_E_UNAVAILABLE;
				observed = sample;
			}
			if (!observed.source) return GAKU_E_UNAVAILABLE;
			*output = observed;
			return GAKU_OK;
		}

		GakuStatus CaptureSource(const GakuRuntimeService& runtime, GakuLiveMusicSourceReceiverV1 receive,
			void* userData, const char*& error)
		{
			error = "The Unity Live music bindings are unavailable.";
			if (!EnsureExports(runtime) || (!live_.ready && !ResolveLive()) ||
				(!capture_.ready && !ResolveCapture())) return GAKU_E_UNAVAILABLE;

			BoundClip bound{};
			for (void* presenter : FindPresenters())
			{
				void* controller{};
				void* source{};
				void* master{};
				if (!ReadLiveTarget(presenter, controller, source, master)) continue;
				if (!FindBoundClip(source, master, bound))
				{
					error = "The Live BGM clip or its master timeline mapping is ambiguous.";
					return GAKU_E_UNAVAILABLE;
				}
			}
			if (!bound.clip)
			{
				error = "No BGM clip is bound to the playing Live.";
				return GAKU_E_UNAVAILABLE;
			}

			const auto rate = Read<int32_t>(capture_.getFrequency, bound.clip);
			const auto channels = Read<int32_t>(capture_.getChannels, bound.clip);
			const auto frames = Read<int32_t>(capture_.getSamples, bound.clip);
			const auto loadType = Read<int32_t>(capture_.getLoadType, bound.clip);
			const auto loop = Read<bool>(capture_.getLoop, bound.asset);
			if (!rate || *rate < 8000 || *rate > 384000 || !channels || *channels < 1 || *channels > 8 ||
				!frames || *frames <= 0 || !loadType || *loadType < 0 || *loadType > 2 || !loop)
			{
				error = "The bound Live AudioClip has unsupported audio metadata.";
				return GAKU_E_UNAVAILABLE;
			}
			GakuLiveMusicSourceV1 result{GAKU_LIVE_MUSIC_SOURCE_VERSION, sizeof(result), 0u,
				static_cast<uint32_t>(*loadType), static_cast<uint32_t>(*rate), static_cast<uint32_t>(*channels),
				static_cast<uint32_t>(*frames), *loop ? 1u : 0u, bound.start, bound.end, bound.position, bound.rate, {}};
			void* name = Call(capture_.getName, bound.clip);
			ReadClipName(runtime, name, result.clipNameUtf8, sizeof(result.clipNameUtf8));

			const auto values = static_cast<uint64_t>(*frames) * static_cast<uint32_t>(*channels);
			if (*loadType == 0 && values <= kMaxSourceBytes / sizeof(float) && ResolvePcm(runtime))
			{
				void* array = capture_.newArray(capture_.floatClass, static_cast<uintptr_t>(values));
				int32_t offset{};
				void* args[]{array, &offset};
				if (array && Read<bool>(capture_.getData, bound.clip, args).value_or(false))
				{
					error = "Could not retain the Live AudioClip samples.";
					result.format = GAKU_LIVE_MUSIC_PCM_F32;
					return receive(userData, &result, ArrayData(array), static_cast<uint32_t>(values * sizeof(float)));
				}
			}

			error = "The bound Live AudioClip could not be read from its local Octo AssetBundle.";
			if (!ResolveBundle(runtime)) return GAKU_E_UNAVAILABLE;
			result.format = GAKU_LIVE_MUSIC_UNITYFS;
			return ReadSourceBundle(name, result, receive, userData);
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

		static constexpr uint32_t kMaxSourceBytes = 256u * 1024u * 1024u;

		struct CaptureBindings
		{
			Klass* controlTrack{};
			Klass* controlAsset{};
			Field* directorReference{};
			const Method* getTimeScale{};
			const Method* getFrequency{};
			const Method* getChannels{};
			const Method* getSamples{};
			const Method* getLoadType{};
			const Method* getLoop{};
			const Method* getName{};
			bool ready{};

			Klass* floatClass{};
			const Method* getData{};
			void* (*newArray)(Klass*, uintptr_t){};

			Klass* loaderClass{};
			Field* caching{};
			Klass* cachingInterface{};
			Klass* byteClass{};
			const Method* getLoader{};
			const Method* getItem{};
			const Method* getBucket{};
			const Method* getFileName{};
			const Method* getFilePath{};
			const Method* openRead{};
			const Method* getLength{};
			const Method* read{};
			const Method* close{};
			const Method* (*getVirtualMethod)(void*, const Method*){};
			bool bundleReady{};
		} capture_;

		struct BoundClip
		{
			void* clip{};
			void* asset{};
			double start{};
			double end{};
			double position{};
			double rate{};
		};

		struct ClipSpan
		{
			double start{};
			double end{};
			double localStart{};
			double rate{1.0};
		};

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

		bool ResolveCapture()
		{
			const auto* core = OpenImage("UnityEngine.CoreModule.dll");
			const auto* campus = OpenImage("campus-submodule.Runtime.dll");
			const auto* timeline = OpenImage("Unity.Timeline.dll");
			const auto* audio = OpenImage("UnityEngine.AudioModule.dll");
			if (!core || !campus || !timeline || !audio) return false;
			const auto object = api_.findClass(core, "UnityEngine", "Object");
			const auto timelineClip = api_.findClass(timeline, "UnityEngine.Timeline", "TimelineClip");
			const auto audioClip = api_.findClass(audio, "UnityEngine", "AudioClip");
			capture_.controlTrack = api_.findClass(campus, "Campus.Timeline", "CampusDirectorControlTrack");
			capture_.controlAsset = api_.findClass(campus, "Campus.Timeline", "CampusDirectorControlAsset");
			capture_.ready = object && timelineClip && audioClip && capture_.controlTrack && capture_.controlAsset &&
				(capture_.getName = api_.findMethod(object, "get_name", 0)) &&
				(capture_.directorReference = api_.findField(capture_.controlAsset, "directorReference")) &&
				(capture_.getTimeScale = api_.findMethod(timelineClip, "get_timeScale", 0)) &&
				(capture_.getFrequency = api_.findMethod(audioClip, "get_frequency", 0)) &&
				(capture_.getChannels = api_.findMethod(audioClip, "get_channels", 0)) &&
				(capture_.getSamples = api_.findMethod(audioClip, "get_samples", 0)) &&
				(capture_.getLoadType = api_.findMethod(audioClip, "get_loadType", 0)) &&
				(capture_.getLoop = api_.findMethod(live_.audioAsset, "get_loop", 0));
			return capture_.ready;
		}

		bool ResolveArrayAllocator(const GakuRuntimeService& runtime)
		{
			if (!capture_.newArray)
				capture_.newArray = Export<decltype(capture_.newArray)>(runtime, "il2cpp_array_new");
			return capture_.newArray != nullptr;
		}

		bool ResolvePcm(const GakuRuntimeService& runtime)
		{
			if (capture_.getData) return true;
			const auto* audio = OpenImage("UnityEngine.AudioModule.dll");
			const auto* system = OpenImage("mscorlib.dll");
			if (!audio || !system || !ResolveArrayAllocator(runtime)) return false;
			const auto klass = api_.findClass(audio, "UnityEngine", "AudioClip");
			capture_.floatClass = api_.findClass(system, "System", "Single");
			const auto methods = Export<const Method* (*)(Klass*, void**)>(runtime, "il2cpp_class_get_methods");
			const auto name = Export<const char* (*)(const Method*)>(runtime, "il2cpp_method_get_name");
			const auto arity = Export<uint32_t (*)(const Method*)>(runtime, "il2cpp_method_get_param_count");
			const auto param = Export<const Type* (*)(const Method*, uint32_t)>(runtime, "il2cpp_method_get_param");
			const auto typeKind = Export<int (*)(const Type*)>(runtime, "il2cpp_type_get_type");
			if (!klass || !capture_.floatClass || !methods || !name || !arity || !param || !typeKind) return false;
			void* iterator{};
			while (const auto* method = methods(klass, &iterator))
			{
				// DMM 2026-11-08 dump: AudioClip.GetData has both array and Span
				// overloads. Only the array overload takes a managed reference.
				constexpr int szArray = 0x1d;
				if (std::strcmp(name(method), "GetData") == 0 && arity(method) == 2 &&
					typeKind(param(method, 0)) == szArray)
				{
					capture_.getData = method;
					return true;
				}
			}
			return false;
		}

		bool ResolveBundle(const GakuRuntimeService& runtime)
		{
			if (capture_.bundleReady) return true;
			const auto* octo = OpenImage("Octo.dll");
			const auto* campus = OpenImage("campus-submodule.Runtime.dll");
			const auto* system = OpenImage("mscorlib.dll");
			if (!octo || !campus || !system || !ResolveArrayAllocator(runtime)) return false;
			const auto manager = api_.findClass(octo, "Octo", "OctoManager");
			const auto baseLoader = api_.findClass(octo, "Octo.Loader", "OctoBaseLoader");
			const auto streams = api_.findClass(campus, "Campus.Common", "MaskedHeaderStreamUtility");
			const auto stream = api_.findClass(system, "System.IO", "Stream");
			capture_.loaderClass = api_.findClass(octo, "Octo.Loader", "OctoAssetBundleLoader");
			capture_.cachingInterface = api_.findClass(octo, "Octo", "IOctoCaching");
			capture_.byteClass = api_.findClass(system, "System", "Byte");
			capture_.bundleReady = manager && baseLoader && streams && stream && capture_.loaderClass &&
				capture_.byteClass && capture_.cachingInterface &&
				(capture_.getVirtualMethod = Export<decltype(capture_.getVirtualMethod)>(
					runtime, "il2cpp_object_get_virtual_method")) &&
				(capture_.caching = api_.findField(baseLoader, "_octoCaching")) &&
				(capture_.getLoader = api_.findMethod(manager, "get_AssetBundleLoader", 0)) &&
				(capture_.getItem = api_.findMethod(capture_.loaderClass, "GetItemByName", 1)) &&
				(capture_.getBucket = api_.findMethod(capture_.loaderClass, "GetStorageBucket", 1)) &&
				(capture_.getFileName = api_.findMethod(capture_.loaderClass, "GetStorageFileName", 1)) &&
				(capture_.getFilePath = api_.findMethod(capture_.cachingInterface, "GetFilePath", 3)) &&
				(capture_.openRead = api_.findMethod(streams, "OpenReadStream", 2)) &&
				(capture_.getLength = api_.findMethod(stream, "get_Length", 0)) &&
				(capture_.read = api_.findMethod(stream, "Read", 3)) &&
				(capture_.close = api_.findMethod(stream, "Close", 0));
			return capture_.bundleReady;
		}

		template <typename T>
		static T Export(const GakuRuntimeService& runtime, const char* name)
		{
			const auto module = runtime.getGameAssembly ? static_cast<HMODULE>(runtime.getGameAssembly()) : nullptr;
			return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
		}

		static void ReadClipName(const GakuRuntimeService& runtime, void* name, char* buffer, int capacity)
		{
			if (!name) return;
			const auto chars = Export<const wchar_t* (*)(void*)>(runtime, "il2cpp_string_chars");
			const auto length = Export<int32_t (*)(void*)>(runtime, "il2cpp_string_length");
			if (chars && length && length(name) > 0)
				WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, chars(name), length(name),
					buffer, capacity - 1, nullptr, nullptr);
		}

		GakuStatus ReadSourceBundle(void* name, const GakuLiveMusicSourceV1& source,
			GakuLiveMusicSourceReceiverV1 receive, void* userData) const
		{
			// DMM 2026-11-08 dump: OctoAssetBundleLoader.LoadFromFileAsync gets
			// the cache path from these methods. MaskedHeaderStreamUtility.OpenReadStream
			// opens a fresh, decoded stream without reloading the bundle or moving
			// the active stream's file position.
			void* loader = Call(capture_.getLoader, nullptr);
			if (!name || !Is(capture_.loaderClass, loader)) return GAKU_E_UNAVAILABLE;
			void* caching = api_.getFieldObject(capture_.caching, loader);
			if (!Is(capture_.cachingInterface, caching)) return GAKU_E_UNAVAILABLE;
			void* itemArgs[]{name};
			void* item = Call(capture_.getItem, loader, itemArgs);
			if (!item) return GAKU_E_UNAVAILABLE;
			void* nameArgs[]{item};
			void* bucket = Call(capture_.getBucket, loader, nameArgs);
			void* fileName = Call(capture_.getFileName, loader, nameArgs);
			if (!bucket || !fileName) return GAKU_E_UNAVAILABLE;
			void* pathArgs[]{bucket, fileName, item};
			void* path = Call(capture_.getVirtualMethod(caching, capture_.getFilePath), caching, pathArgs);
			if (!path) return GAKU_E_UNAVAILABLE;
			void* streamArgs[]{path, name};
			void* stream = Call(capture_.openRead, nullptr, streamArgs);
			if (!stream) return GAKU_E_UNAVAILABLE;

			const auto length = Read<int64_t>(capture_.getVirtualMethod(stream, capture_.getLength), stream);
			void* array = nullptr;
			bool complete = false;
			if (length && *length > 0 && *length <= kMaxSourceBytes)
			{
				array = capture_.newArray(capture_.byteClass, static_cast<uintptr_t>(*length));
				const auto* read = capture_.getVirtualMethod(stream, capture_.read);
				if (array && read)
				{
					int32_t offset = 0;
					while (offset < *length)
					{
						int32_t remaining = static_cast<int32_t>(*length) - offset;
						void* args[]{array, &offset, &remaining};
						const auto count = Read<int32_t>(read, stream, args);
						if (!count || *count <= 0 || *count > remaining) break;
						offset += *count;
					}
					complete = offset == *length;
				}
			}
			Call(capture_.getVirtualMethod(stream, capture_.close), stream);
			return complete ? receive(userData, &source, ArrayData(array), static_cast<uint32_t>(*length))
				: GAKU_E_UNAVAILABLE;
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
			if (!method) return nullptr;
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
			auto* data = static_cast<void**>(ArrayData(array));
			return {data, length};
		}

		void* ArrayData(void* array) const
		{
			return static_cast<char*>(array) + api_.getArrayHeaderSize();
		}

		std::span<void*> FindPresenters() const
		{
			int inactive = 0; // FindObjectsInactive.Exclude
			int sortMode = 0; // FindObjectsSortMode.None
			void* args[]{TypeObject(live_.presenter), &inactive, &sortMode};
			return args[0] ? Refs(Call(live_.findPresenters, nullptr, args), 16) : std::span<void*>{};
		}

		bool HasGraph(void* director) const
		{
			void* graph = Call(live_.getGraph, director);
			void* value = Is(live_.graphClass, graph) ? api_.unbox(graph) : nullptr;
			return value && Read<bool>(live_.isGraphValid, value).value_or(false);
		}

		bool ReadLiveTarget(void* presenter, void*& controller, void*& source, void*& master) const
		{
			if (!Is(live_.presenter, presenter)) return false;
			controller = api_.getFieldObject(live_.controller, presenter);
			source = api_.getFieldObject(live_.bgmSource, presenter);
			if (!Is(live_.controllerClass, controller) || !IsAlive(controller) ||
				!Is(live_.sourceClass, source) || !IsAlive(source)) return false;
			master = Call(live_.getMaster, controller);

			// A stopped director can still have an asset and a remembered time.
			return Is(live_.director, master) && IsAlive(master) && HasGraph(master);
		}

		bool SampleLive(void* presenter, GakuLiveMusicClockObservationV1& sample) const
		{
			void* controller{};
			void* source{};
			void* master{};
			if (!ReadLiveTarget(presenter, controller, source, master)) return false;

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

		template<typename Visitor>
		bool VisitTrackClips(void* director, Klass* trackClass, void* binding, Visitor visit) const
		{
			void* timeline = Call(live_.getAsset, director);
			if (!Is(live_.timeline, timeline)) return true;
			const auto trackCount = Read<int32_t>(live_.getTrackCount, timeline);
			if (!trackCount || *trackCount < 0 || *trackCount > 256) return false;
			for (int32_t index = 0; index < *trackCount; ++index)
			{
				void* trackArgs[]{&index};
				void* track = Call(live_.getTrack, timeline, trackArgs);
				if (!Is(trackClass, track)) continue;
				void* bindingArgs[]{track};
				if (binding && Call(live_.getBinding, director, bindingArgs) != binding) continue;
				for (void* clip : Refs(Call(live_.getClips, track), 64))
				{
					if (clip && !visit(clip)) return false;
				}
			}
			return true;
		}

		bool SampleDirector(void* director, void* source, GakuLiveMusicClockObservationV1& sample) const
		{
			const auto time = Read<double>(live_.getDirectorTime, director);
			if (!time || !std::isfinite(*time)) return false;

			// DMM 2026-11-08 dump: CampusLiveBinder.ReplaceBGM sets the BGM
			// AudioPlayableAsset's clip. TimelineClip.ToLocalTime includes clip-in
			// and speed. Compare bindings so unrelated scene audio is excluded.
			return VisitTrackClips(director, live_.audioTrack, source, [&](void* clip) {
				const auto start = Read<double>(live_.getClipStart, clip);
				const auto end = Read<double>(live_.getClipEnd, clip);
				if (!start || !end || !std::isfinite(*start) || !std::isfinite(*end) ||
					*time < *start || *time >= *end)
					return true;
				void* asset = Call(live_.getClipAsset, clip);
				if (!Is(live_.audioAsset, asset) || sample.source) return false;
				void* audioClip = Call(live_.getAudioClip, asset);
				if (!IsAlive(audioClip)) return false;
				const auto position = ClipTime(clip, *time);
				const auto directorId = Read<int32_t>(live_.getInstanceId, director);
				const auto clipId = Read<int32_t>(live_.getInstanceId, audioClip);
				if (!position || !std::isfinite(*position) || *position < 0.0 || !directorId || !clipId)
					return false;
				const auto sourceId = (static_cast<uint64_t>(static_cast<uint32_t>(*directorId)) << 32) |
					static_cast<uint32_t>(*clipId);
				sample = {GAKU_LIVE_MUSIC_CLOCK_VERSION, sizeof(sample), GAKU_LIVE_MUSIC_UNITY_TIMELINE,
					0u, sourceId, *position, 0.0};
				return true;
			});
		}

		std::optional<double> ClipTime(void* clip, double time) const
		{
			void* args[]{&time};
			return Read<double>(live_.toClipTime, clip, args);
		}

		std::optional<ClipSpan> ReadClipSpan(void* clip) const
		{
			const auto start = Read<double>(live_.getClipStart, clip);
			const auto end = Read<double>(live_.getClipEnd, clip);
			const auto rate = Read<double>(capture_.getTimeScale, clip);
			if (!start || !end || !rate || !std::isfinite(*start) || !std::isfinite(*end) ||
				!std::isfinite(*rate) || *start < 0.0 || *end <= *start || *rate <= 0.0)
				return std::nullopt;
			const auto position = ClipTime(clip, *start);
			if (!position || !std::isfinite(*position) || *position < 0.0) return std::nullopt;
			return ClipSpan{*start, *end, *position, *rate};
		}

		bool FindBoundClip(void* source, void* master, BoundClip& bound) const
		{
			if (!FindAudioOnDirector(master, source, {}, bound)) return false;

			// DMM 2026-11-08 dump: get_ControlDirectors resolves these assets via
			// the master; CampusDirectorControlAsset.CreatePlayable uses
			// DirectorControlPlayable to drive the child's clip-local time.
			return VisitTrackClips(master, capture_.controlTrack, nullptr, [&](void* controlClip) {
				void* asset = Call(live_.getClipAsset, controlClip);
				if (!Is(capture_.controlAsset, asset)) return true;
				void* reference = api_.getFieldObject(capture_.directorReference, asset);
				if (!reference) return false;
				const auto* resolve = api_.findMethod(api_.getObjectClass(reference), "Resolve", 1);
				void* args[]{master};
				void* child = Call(resolve, api_.unbox(reference), args);
				if (child == master || !Is(live_.director, child) || !IsAlive(child)) return true;
				return FindAudioOnDirector(child, source, ReadClipSpan(controlClip), bound, true);
			});
		}

		bool FindAudioOnDirector(void* director, void* source, const std::optional<ClipSpan>& control,
			BoundClip& bound, bool isChild = false) const
		{
			return VisitTrackClips(director, live_.audioTrack, source, [&](void* timelineClip) {
				void* asset = Call(live_.getClipAsset, timelineClip);
				if (!Is(live_.audioAsset, asset)) return false;
				void* clip = Call(live_.getAudioClip, asset);
				if (!IsAlive(clip)) return true;
				const auto audio = ReadClipSpan(timelineClip);
				if (!audio || (isChild && !control)) return false;
				if (audio->end - audio->start < 1e-7) return true;

				double start = audio->start, end = audio->end;
				double position = audio->localStart, rate = audio->rate;
				if (control)
				{
					start = (std::max)(control->start, control->start + (audio->start - control->localStart) / control->rate);
					end = (std::min)(control->end, control->start + (audio->end - control->localStart) / control->rate);
					const double childTime = control->localStart + (start - control->start) * control->rate;
					position += ((std::max)(childTime, audio->start) - audio->start) * rate;
					rate *= control->rate;
				}
				if (end <= start) return true;
				if (bound.clip || !std::isfinite(rate) || !std::isfinite(position)) return false;
				bound = {clip, asset, start, end, position, rate};
				return true;
			});
		}

		bool exportsReady_{};
	};
}
