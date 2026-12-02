// Generates the fuzz_pmx seeds in mayhem/fuzz_pmx/testsuite/ (committed; not built by build.sh).
// The x86 engine cannot export PMX (X86Engine::SerializeData returns RC_UNSUPPORTED), so the seeds
// are written with the schema's own generated flatbuffers builders (pmx_generated.h). The x86 op
// kernels do not implement DeserializeData either, so the seeds have no op nodes (a topo node with no
// op in its partition is a null KernelImpl in RuntimeImpl::Init): graph I/O, shapes and constants only.
//
// Build + run inside the commit image:
//   clang++ -std=c++11 -I/mayhem/src -I/opt/toolchains/deps/flatbuffers-2.0.8/src/include \
//     mayhem/fuzz/gen_pmx_seeds.cc -o /tmp/gen_pmx_seeds && /tmp/gen_pmx_seeds mayhem/fuzz_pmx/testsuite
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "flatbuffers/flatbuffers.h"
#include "ppl/nn/models/pmx/generated/pmx_generated.h"

using namespace ppl::nn::pmx;
using flatbuffers::FlatBufferBuilder;
using flatbuffers::Offset;

static int WriteFile(const std::string& path, const FlatBufferBuilder& fbb) {
    FILE* fp = fopen(path.c_str(), "wb");
    if (!fp) {
        perror(path.c_str());
        return 1;
    }
    fwrite(fbb.GetBufferPointer(), 1, fbb.GetSize(), fp);
    fclose(fp);
    return 0;
}

static Offset<Model> Finish(FlatBufferBuilder& fbb, Offset<GraphTopo> topo, Offset<GraphData> data) {
    std::vector<uint8_t> no_data; // present but empty: the loader dereferences engines[i].data unchecked
    std::vector<Offset<Engine>> engines = {CreateEngineDirect(fbb, "x86", &no_data)};
    auto graph = CreateGraph(fbb, topo, data);
    return CreateModelDirect(fbb, 1, &engines, graph, "mayhem");
}

// x -> (graph input == graph output), float32 [1,4].
static int GenPassthrough(const std::string& dir) {
    FlatBufferBuilder fbb;
    std::vector<Offset<Edge>> edges = {CreateEdgeDirect(fbb, "x")};
    std::vector<Offset<Node>> nodes;
    std::vector<uint32_t> none, in = {0}, out = {0};
    auto topo = CreateGraphTopoDirect(fbb, "passthrough", &edges, &nodes, &none, &in, &out, &none);

    std::vector<int64_t> dims = {1, 4};
    std::vector<Offset<Shape>> shapes = {CreateShapeDirect(fbb, 0, DataType_FLOAT32, DataFormat_NDARRAY, &dims)};
    std::vector<Offset<NodeInfo>> ninfo;
    std::vector<Offset<Constant>> consts;
    std::vector<Offset<Partition>> parts = {CreatePartitionDirect(fbb, 0, &ninfo, &consts)};
    std::vector<uint8_t> shared;
    auto data = CreateGraphDataDirect(fbb, &shapes, &parts, &shared);

    FinishModelBuffer(fbb, Finish(fbb, topo, data));
    return WriteFile(dir + "/passthrough.pmx", fbb);
}

// Graph outputs x (input) and w (a float32 [1,4] constant in shared_data). No op nodes: a topo node
// needs an x86 op kernel in its partition, and the x86 kernels cannot be deserialized from PMX.
static int GenConstOutput(const std::string& dir) {
    FlatBufferBuilder fbb;
    std::vector<Offset<Edge>> edges = {CreateEdgeDirect(fbb, "x"), CreateEdgeDirect(fbb, "w")};
    std::vector<Offset<Node>> nodes;
    std::vector<uint32_t> none, constants = {1}, in = {0}, out = {0, 1};
    auto topo = CreateGraphTopoDirect(fbb, "const_output", &edges, &nodes, &constants, &in, &out, &none);

    std::vector<int64_t> dims = {1, 4};
    std::vector<Offset<Shape>> shapes;
    for (uint32_t e = 0; e < 2; ++e) {
        shapes.push_back(CreateShapeDirect(fbb, e, DataType_FLOAT32, DataFormat_NDARRAY, &dims));
    }
    const float w[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    std::vector<uint8_t> shared(sizeof(w));
    memcpy(shared.data(), w, sizeof(w));
    std::vector<Offset<NodeInfo>> ninfo;
    std::vector<Offset<Constant>> consts = {CreateConstant(fbb, 1, 0, 0, sizeof(w))};
    std::vector<Offset<Partition>> parts = {CreatePartitionDirect(fbb, 0, &ninfo, &consts)};
    auto data = CreateGraphDataDirect(fbb, &shapes, &parts, &shared);

    FinishModelBuffer(fbb, Finish(fbb, topo, data));
    return WriteFile(dir + "/const_output.pmx", fbb);
}

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <out dir>\n", argv[0]);
        return 2;
    }
    return GenPassthrough(argv[1]) | GenConstOutput(argv[1]);
}
