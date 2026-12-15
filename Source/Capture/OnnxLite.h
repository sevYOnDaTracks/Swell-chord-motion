#pragma once

// A small ONNX interpreter, just big enough for Spotify's Basic Pitch model (nmp.onnx): float and int64
// tensors, and the 23 operators its graph uses. No dependency (no ONNX Runtime, no protobuf library).
// The graph is read once; run() can be called from several threads at the same time.

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace swell::capture
{
struct Tensor
{
    enum class Type { float32, int64 };
    Type type = Type::float32;
    std::vector<int64_t> shape;
    std::vector<float> f;     // when float32 (booleans are 0 / 1)
    std::vector<int64_t> i;   // when int64 (int32 and booleans of shapes are stored here too)

    size_t size() const;
    bool isInt() const { return type == Type::int64; }
    static Tensor floats (std::vector<int64_t> shape, std::vector<float> values = {});
    static Tensor ints (std::vector<int64_t> shape, std::vector<int64_t> values);
};

class OnnxLite
{
public:
    // Reads a serialized ModelProto. Throws std::runtime_error on anything it does not support.
    OnnxLite (const void* data, size_t size);

    // Runs the graph on its single input; returns the outputs in graph order
    std::vector<Tensor> run (const Tensor& input) const;

    const std::vector<std::string>& outputNames() const { return outputs; }

    struct Attribute
    {
        int64_t i = 0;
        float f = 0.0f;
        std::string s;
        std::vector<int64_t> ints;
        std::vector<float> floats;
        bool hasInt = false;
    };
    struct Node
    {
        std::string op;
        std::vector<int> inputs, outputs;   // value slots, -1 = optional input left out
        std::map<std::string, Attribute> attributes;
        std::vector<int> freeAfter;         // slots no longer needed once this node ran
    };

private:
    std::vector<Node> nodes;
    std::vector<std::shared_ptr<const Tensor>> constants;   // per slot, set for initializers
    int numSlots = 0, inputSlot = -1;
    std::vector<int> outputSlots;
    std::vector<std::string> outputs;
};
} // namespace swell::capture
