#include "CoreMLNetwork.h"

#import <CoreML/CoreML.h>
#import <Foundation/Foundation.h>

using namespace juce;

namespace delta
{
    namespace
    {
        String u8 (const char* s) { return String (CharPointer_UTF8 (s)); }

        File cacheDirectory()
        {
            return File::getSpecialLocation (File::userHomeDirectory)
                       .getChildFile ("Library/Caches/SLOWHAND/Delta");
        }

        /** Copies an MLMultiArray (any strides, fp16/fp32/fp64) into a dense float array. */
        bool copyOut (MLMultiArray* a, float* dst, size_t expected)
        {
            if (a == nil || (size_t) a.count != expected)
                return false;

            const NSInteger rank = (NSInteger) a.shape.count;
            std::vector<NSInteger> shape ((size_t) rank), strides ((size_t) rank);
            for (NSInteger i = 0; i < rank; ++i)
            {
                shape[(size_t) i] = a.shape[(NSUInteger) i].integerValue;
                strides[(size_t) i] = a.strides[(NSUInteger) i].integerValue;
            }

            bool dense = true;
            for (NSInteger i = rank - 1, s = 1; i >= 0; --i)
            {
                if (shape[(size_t) i] > 1 && strides[(size_t) i] != s) dense = false;
                s *= shape[(size_t) i];
            }

            const void* base = a.dataPointer;
            auto load = [&] (size_t off) -> float
            {
                switch (a.dataType)
                {
                    case MLMultiArrayDataTypeFloat32: return ((const float*) base)[off];
                    case MLMultiArrayDataTypeDouble:  return (float) ((const double*) base)[off];
#if defined (__arm64__) || defined (__aarch64__)
                    case MLMultiArrayDataTypeFloat16: return (float) ((const __fp16*) base)[off];
#else
                    case MLMultiArrayDataTypeFloat16:
                    {
                        const uint16_t h = ((const uint16_t*) base)[off];
                        const uint32_t sign = (uint32_t) (h & 0x8000) << 16;
                        int e = (h >> 10) & 0x1f;
                        uint32_t m = h & 0x3ff, bits;
                        if (e == 0) { if (m == 0) bits = sign; else { e = 1; while (! (m & 0x400)) { m <<= 1; --e; } m &= 0x3ff; bits = sign | (uint32_t) (e + 112) << 23 | m << 13; } }
                        else if (e == 31) bits = sign | 0x7f800000u | m << 13;
                        else bits = sign | (uint32_t) (e + 112) << 23 | m << 13;
                        float f; std::memcpy (&f, &bits, 4); return f;
                    }
#endif
                    default: return 0.0f;
                }
            };

            if (dense && a.dataType == MLMultiArrayDataTypeFloat32)
            {
                std::memcpy (dst, base, expected * sizeof (float));
                return true;
            }

            std::vector<NSInteger> idx ((size_t) rank, 0);
            for (size_t n = 0; n < expected; ++n)
            {
                size_t off = 0;
                for (NSInteger i = 0; i < rank; ++i) off += (size_t) (idx[(size_t) i] * strides[(size_t) i]);
                dst[n] = load (off);
                for (NSInteger i = rank - 1; i >= 0; --i)
                {
                    if (++idx[(size_t) i] < shape[(size_t) i]) break;
                    idx[(size_t) i] = 0;
                }
            }
            return true;
        }

        class CoreMLNetwork final : public StemNetwork
        {
        public:
            CoreMLNetwork (MLModel* m, int segment) API_AVAILABLE (macos (13.0))
                : model ((__bridge_retained void*) m), L (segment) {}

            ~CoreMLNetwork() override
            {
                if (model != nullptr)
                    CFRelease (model);
            }

            int getSegmentLength() const override { return L; }

            bool run (const float* mix, const float* spec, float* freq, float* time, String& error) override
            {
                if (@available (macOS 13.0, *))
                {
                    @autoreleasepool
                    {
                        MLModel* m = (__bridge MLModel*) model;
                        const int T = getNumFrames();
                        NSError* err = nil;

                        MLMultiArray* mixArr = [[MLMultiArray alloc] initWithDataPointer: (void*) mix
                                                                                    shape: @[ @1, @2, @(L) ]
                                                                                 dataType: MLMultiArrayDataTypeFloat32
                                                                                  strides: @[ @(2 * L), @(L), @1 ]
                                                                              deallocator: nil
                                                                                    error: &err];
                        MLMultiArray* specArr = [[MLMultiArray alloc] initWithDataPointer: (void*) spec
                                                                                     shape: @[ @1, @4, @(nbins), @(T) ]
                                                                                  dataType: MLMultiArrayDataTypeFloat32
                                                                                   strides: @[ @(4 * nbins * T), @(nbins * T), @(T), @1 ]
                                                                               deallocator: nil
                                                                                     error: &err];
                        if (mixArr == nil || specArr == nil)
                        {
                            error = "Core ML input: " + String (err != nil ? err.localizedDescription.UTF8String : "?");
                            return false;
                        }

                        NSDictionary* dict = @{ @"mix": [MLFeatureValue featureValueWithMultiArray: mixArr],
                                                @"spec": [MLFeatureValue featureValueWithMultiArray: specArr] };
                        MLDictionaryFeatureProvider* in = [[MLDictionaryFeatureProvider alloc] initWithDictionary: dict error: &err];
                        id<MLFeatureProvider> out = in != nil ? [m predictionFromFeatures: in error: &err] : nil;
                        if (out == nil)
                        {
                            error = "Core ML: " + String (err != nil ? err.localizedDescription.UTF8String : "prediction failed");
                            return false;
                        }

                        const size_t nFreq = (size_t) numModelSources * 4 * nbins * (size_t) T;
                        const size_t nTime = (size_t) numModelSources * 2 * (size_t) L;
                        if (! copyOut ([out featureValueForName: @"freq"].multiArrayValue, freq, nFreq)
                            || ! copyOut ([out featureValueForName: @"time"].multiArrayValue, time, nTime))
                        {
                            error = "Core ML: unexpected output shape";
                            return false;
                        }
                        return true;
                    }
                }
                error = u8 ("Delta krever macOS 13 eller nyere.");
                return false;
            }

        private:
            void* model = nullptr;   // retained MLModel*
            const int L;
        };

        class CoreMLMaskNetwork final : public MaskNetwork
        {
        public:
            CoreMLMaskNetwork (MLModel* m, int chunk) API_AVAILABLE (macos (13.0))
                : model ((__bridge_retained void*) m), C (chunk) {}

            ~CoreMLMaskNetwork() override
            {
                if (model != nullptr)
                    CFRelease (model);
            }

            int getChunkLength() const override { return C; }

            bool run (const float* spec, float* mask, String& error) override
            {
                if (@available (macOS 13.0, *))
                {
                    @autoreleasepool
                    {
                        MLModel* m = (__bridge MLModel*) model;
                        const int T = getNumFrames(), R = roformer::rows;
                        NSError* err = nil;
                        MLMultiArray* specArr = [[MLMultiArray alloc] initWithDataPointer: (void*) spec
                                                                                     shape: @[ @1, @(R), @(T), @2 ]
                                                                                  dataType: MLMultiArrayDataTypeFloat32
                                                                                   strides: @[ @(R * T * 2), @(T * 2), @2, @1 ]
                                                                               deallocator: nil
                                                                                     error: &err];
                        if (specArr == nil)
                        {
                            error = "Core ML input: " + String (err != nil ? err.localizedDescription.UTF8String : "?");
                            return false;
                        }
                        NSDictionary* dict = @{ @"spec": [MLFeatureValue featureValueWithMultiArray: specArr] };
                        MLDictionaryFeatureProvider* in = [[MLDictionaryFeatureProvider alloc] initWithDictionary: dict error: &err];
                        id<MLFeatureProvider> out = in != nil ? [m predictionFromFeatures: in error: &err] : nil;
                        if (out == nil)
                        {
                            error = "Core ML: " + String (err != nil ? err.localizedDescription.UTF8String : "prediction failed");
                            return false;
                        }
                        if (! copyOut ([out featureValueForName: @"mask"].multiArrayValue, mask,
                                       (size_t) roformer::numStems * (size_t) R * (size_t) T * 2))
                        {
                            error = "Core ML: unexpected output shape";
                            return false;
                        }
                        return true;
                    }
                }
                error = u8 ("Delta krever macOS 13 eller nyere.");
                return false;
            }

        private:
            void* model = nullptr;   // retained MLModel*
            const int C;
        };

        /** Identifies a model package by content (not by date: the AU, the VST3 and the tests each
            have their own copy, and they must share one compiled model): FNV-1a over the model
            spec, plus the size and the first and last MB of the weights. */
        String contentKey (const File& pkg)
        {
            uint64 h = 1469598103934665603ull;
            auto add = [&h] (const void* data, size_t n)
            {
                auto* p = static_cast<const uint8*> (data);
                for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
            };
            MemoryBlock spec;
            pkg.getChildFile ("Data/com.apple.CoreML/model.mlmodel").loadFileAsData (spec);
            add (spec.getData(), spec.getSize());
            const auto weights = pkg.getChildFile ("Data/com.apple.CoreML/weights/weight.bin");
            const int64 size = weights.getSize();
            add (&size, sizeof (size));
            if (FileInputStream in (weights); in.openedOk())
            {
                HeapBlock<char> buf (1 << 20);
                for (int64 at : { (int64) 0, jmax ((int64) 0, size - (1 << 20)) })
                {
                    in.setPosition (at);
                    add (buf.get(), (size_t) in.read (buf.get(), 1 << 20));
                }
            }
            return String::toHexString ((int64) h);
        }

        /** Compiles (cached by content, see contentKey) and loads an .mlpackage. */
        MLModel* loadModel (const File& pkg, const String& name, String& error,
                            const std::function<void (const String&)>& status) API_AVAILABLE (macos (13.0))
        {
            if (! pkg.isDirectory())
            {
                error = u8 ("Fant ikke modellen (") + name + u8 (".mlpackage). Installer Delta på nytt.");
                return nil;
            }
            NSError* err = nil;
            auto cached = cacheDirectory().getChildFile (name + "-" + contentKey (pkg) + ".mlmodelc");

            if (! cached.isDirectory())
            {
                if (status) status (u8 ("Forbereder modellen (kun første gang) …"));
                NSURL* src = [NSURL fileURLWithPath: [NSString stringWithUTF8String: pkg.getFullPathName().toRawUTF8()]];
                NSURL* compiled = [MLModel compileModelAtURL: src error: &err];
                if (compiled == nil)
                {
                    error = u8 ("Kunne ikke kompilere modellen: ") + String (err != nil ? err.localizedDescription.UTF8String : "?");
                    return nil;
                }
                auto tmp = File (String (compiled.path.UTF8String));
                cacheDirectory().createDirectory();
                for (auto& old : cacheDirectory().findChildFiles (File::findDirectories, false, name + "-*.mlmodelc"))
                    old.deleteRecursively();
                if (! tmp.copyDirectoryTo (cached))
                    cached = tmp;   // cache not writable (sandbox): use the temporary copy
            }

            if (status) status (u8 ("Laster modellen …"));
            MLModelConfiguration* cfg = [[MLModelConfiguration alloc] init];
            // GPU is both the fastest and the most accurate here (the Neural Engine is fp16-only
            // and loses a lot of precision on these networks).
            cfg.computeUnits = MLComputeUnitsCPUAndGPU;
            NSURL* url = [NSURL fileURLWithPath: [NSString stringWithUTF8String: cached.getFullPathName().toRawUTF8()]];
            MLModel* m = [MLModel modelWithContentsOfURL: url configuration: cfg error: &err];
            if (m == nil)
            {
                cached.deleteRecursively();
                error = u8 ("Kunne ikke laste modellen: ") + String (err != nil ? err.localizedDescription.UTF8String : "?");
            }
            return m;
        }

        File findResource (const String& name)
        {
            // .../Delta.component/Contents/MacOS/Delta  ->  .../Contents/Resources/<name>
            auto exe = File::getSpecialLocation (File::currentExecutableFile);
            for (auto dir = exe.getParentDirectory(); dir.exists() && ! dir.isRoot(); dir = dir.getParentDirectory())
            {
                auto candidate = dir.getChildFile ("Resources/" + name);
                if (candidate.isDirectory())
                    return candidate;
                if (dir.getFileName() == "Contents")
                    break;
            }
            // tests / development: DELTA_MODEL_DIR is set by CMake
           #ifdef DELTA_MODEL_DIR
            auto dev = File (DELTA_MODEL_DIR).getChildFile (name);
            if (dev.isDirectory())
                return dev;
           #endif
            return {};
        }
    }

    File findBundledModel()        { return findResource ("Delta6s.mlpackage"); }
    File findBundledMaskModel()    { return findResource ("DeltaRoformer.mlpackage"); }

    std::unique_ptr<StemNetwork> loadCoreMLNetwork (const File& pkg, String& error,
                                                    const std::function<void (const String&)>& status)
    {
        if (@available (macOS 13.0, *))
        {
            @autoreleasepool
            {
                MLModel* m = loadModel (pkg, "Delta6s", error, status);
                if (m == nil)
                    return nullptr;
                int segment = 343980;
                if (NSString* seg = m.modelDescription.metadata[MLModelCreatorDefinedKey][@"segment"])
                    segment = (int) seg.integerValue;
                return std::make_unique<CoreMLNetwork> (m, segment);
            }
        }
        error = u8 ("Delta krever macOS 13 eller nyere.");
        return nullptr;
    }

    std::unique_ptr<MaskNetwork> loadCoreMLMaskNetwork (const File& pkg, String& error,
                                                        const std::function<void (const String&)>& status)
    {
        // the RoFormer model uses macOS 15 ops (fused attention)
        if (@available (macOS 15.0, *))
        {
            @autoreleasepool
            {
                MLModel* m = loadModel (pkg, "DeltaRoformer", error, status);
                if (m == nil)
                    return nullptr;
                int chunk = 588800;
                if (NSString* c = m.modelDescription.metadata[MLModelCreatorDefinedKey][@"chunk"])
                    chunk = (int) c.integerValue;
                return std::make_unique<CoreMLMaskNetwork> (m, chunk);
            }
        }
        error = u8 ("Den nye modellen krever macOS 15 eller nyere.");
        return nullptr;
    }
}
