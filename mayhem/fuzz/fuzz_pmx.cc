// libFuzzer harness: PMX (flatbuffers) model bytes -> ppl.nn x86 runtime.
// pmx::RuntimeBuilder::LoadModel(buf, len, resources, options) + Preprocess() + CreateRuntime().
//
// LoadModel reads the buffer with pmx::GetModel() and performs no flatbuffers verification; upstream
// marks the PMX format "under heavily developing and should not be used in production environment"
// (CMakeLists.txt, PPLNN_ENABLE_PMX_MODEL). A PMX buffer is defined by the flatbuffers schema
// (src/ppl/nn/models/pmx/schema/pmx.fbs), so the harness first applies the schema's own generated
// verifier, pmx::VerifyModelBuffer(), and rejects (-1) buffers that are not a valid Model, so findings
// are in the graph parser and op deserializers rather than raw flatbuffers offset reads.
#include <cstdint>
#include <memory>

#include "flatbuffers/flatbuffers.h"
#include "ppl/common/log.h"
#include "ppl/nn/engines/x86/engine_factory.h"
#include "ppl/nn/engines/x86/options.h"
// runtime_builder_factory.h before pmx_generated.h: the generated header declares a flatbuffers table
// ppl::nn::pmx::Engine that would otherwise shadow ppl::nn::Engine inside pmx::RuntimeBuilder::Resources.
#include "ppl/nn/models/pmx/runtime_builder_factory.h"
#include "ppl/nn/models/pmx/generated/pmx_generated.h"
#include "ppl/nn/runtime/runtime.h"

using namespace ppl::nn;
using namespace ppl::common;

extern "C" int LLVMFuzzerInitialize(int*, char***) {
    GetCurrentLogger()->SetLogLevel(LOG_LEVEL_FATAL);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    flatbuffers::Verifier verifier(data, size);
    if (!pmx::VerifyModelBuffer(verifier)) {
        return -1;
    }

    x86::EngineOptions options;
    options.mm_policy = x86::MM_COMPACT;
    std::unique_ptr<ppl::nn::Engine> engine(x86::EngineFactory::Create(options));
    if (!engine) {
        return 0;
    }

    std::unique_ptr<pmx::RuntimeBuilder> builder(pmx::RuntimeBuilderFactory::Create());
    if (!builder) {
        return 0;
    }

    ppl::nn::Engine* engines[] = {engine.get()};
    pmx::RuntimeBuilder::Resources resources;
    resources.engines = engines;
    resources.engine_num = 1;
    pmx::LoadModelOptions opt;
    if (builder->LoadModel((const char*)data, size, resources, opt) != RC_SUCCESS) {
        return 0;
    }
    if (builder->Preprocess() != RC_SUCCESS) {
        return 0;
    }
    std::unique_ptr<Runtime> runtime(builder->CreateRuntime());
    return 0;
}
