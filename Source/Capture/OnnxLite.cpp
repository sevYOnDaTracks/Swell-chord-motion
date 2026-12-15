#include "OnnxLite.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace swell::capture
{
namespace
{
//==============================================================================
// Protocol buffers, wire format only
struct Field;

struct Reader
{
    const uint8_t* p;
    const uint8_t* end;

    bool done() const { return p >= end; }

    uint64_t varint()
    {
        uint64_t result = 0;
        for (int shift = 0; shift < 64; shift += 7)
        {
            if (p >= end) throw std::runtime_error ("onnx: truncated varint");
            const uint8_t c = *p++;
            result |= (uint64_t) (c & 0x7f) << shift;
            if ((c & 0x80) == 0) return result;
        }
        throw std::runtime_error ("onnx: bad varint");
    }

    Field next();

    void need (size_t n) const { if ((size_t) (end - p) < n) throw std::runtime_error ("onnx: truncated message"); }
    std::string string() const { return { (const char*) p, (size_t) (end - p) }; }
};

struct Field { int number; int wire; uint64_t value; Reader bytes; };

Field Reader::next()
{
    const auto key = varint();
    Field f { (int) (key >> 3), (int) (key & 7), 0, { nullptr, nullptr } };
    switch (f.wire)
    {
        case 0: f.value = varint(); break;
        case 1: need (8); std::memcpy (&f.value, p, 8); p += 8; break;
        case 5: { need (4); uint32_t v; std::memcpy (&v, p, 4); f.value = v; p += 4; break; }
        case 2: { const auto n = (size_t) varint(); need (n); f.bytes = { p, p + n }; p += n; break; }
        default: throw std::runtime_error ("onnx: unsupported wire type");
    }
    return f;
}

float asFloat (uint64_t bits) { float f; const auto v = (uint32_t) bits; std::memcpy (&f, &v, 4); return f; }

void readInts (const Field& f, std::vector<int64_t>& out)
{
    if (f.wire == 2)
    {
        auto r = f.bytes;
        while (! r.done()) out.push_back ((int64_t) r.varint());
    }
    else
        out.push_back ((int64_t) f.value);
}

void readFloats (const Field& f, std::vector<float>& out)
{
    if (f.wire == 2)
        for (auto q = f.bytes.p; q + 4 <= f.bytes.end; q += 4) { float v; std::memcpy (&v, q, 4); out.push_back (v); }
    else
        out.push_back (asFloat (f.value));
}

Tensor readTensor (Reader r, std::string& name)
{
    std::vector<int64_t> dims, ints;
    std::vector<float> floats;
    int dataType = 1;
    Reader raw { nullptr, nullptr };
    while (! r.done())
    {
        const auto f = r.next();
        switch (f.number)
        {
            case 1: readInts (f, dims); break;
            case 2: dataType = (int) f.value; break;
            case 4: readFloats (f, floats); break;
            case 5: case 7: readInts (f, ints); break;
            case 8: name = f.bytes.string(); break;
            case 9: raw = f.bytes; break;
            default: break;
        }
    }

    size_t count = 1;
    for (auto d : dims) count *= (size_t) d;

    if (dataType == 1)
    {
        if (raw.p != nullptr)
        {
            floats.resize ((size_t) (raw.end - raw.p) / 4);
            std::memcpy (floats.data(), raw.p, floats.size() * 4);
        }
        if (floats.size() != count) throw std::runtime_error ("onnx: tensor size mismatch " + name);
        return Tensor::floats (dims, std::move (floats));
    }

    if (raw.p != nullptr)
    {
        const size_t width = dataType == 7 ? 8 : dataType == 6 ? 4 : 1;
        for (auto q = raw.p; q + width <= raw.end; q += width)
        {
            int64_t v = 0;
            if (width == 8) std::memcpy (&v, q, 8);
            else if (width == 4) { int32_t w; std::memcpy (&w, q, 4); v = w; }
            else v = *q;
            ints.push_back (v);
        }
    }
    if (dataType == 6)
        for (auto& v : ints) v = (int32_t) (uint32_t) v;   // negative int32 come as 10-byte varints already
    if (ints.size() != count) throw std::runtime_error ("onnx: tensor size mismatch " + name);
    return Tensor::ints (dims, std::move (ints));
}

//==============================================================================
std::vector<int64_t> stridesOf (const std::vector<int64_t>& shape)
{
    std::vector<int64_t> s (shape.size(), 1);
    for (int d = (int) shape.size() - 2; d >= 0; --d)
        s[(size_t) d] = s[(size_t) d + 1] * shape[(size_t) d + 1];
    return s;
}

size_t product (const std::vector<int64_t>& shape)
{
    size_t n = 1;
    for (auto d : shape) n *= (size_t) d;
    return n;
}

int64_t normAxis (int64_t axis, size_t rank) { return axis < 0 ? axis + (int64_t) rank : axis; }

std::vector<int64_t> intValues (const Tensor& t)
{
    if (t.isInt()) return t.i;
    std::vector<int64_t> v;
    for (auto x : t.f) v.push_back ((int64_t) x);
    return v;
}

double valueAt (const Tensor& t, size_t index) { return t.isInt() ? (double) t.i[index] : (double) t.f[index]; }

// Calls fn (outIndex, offsets...) over the broadcast of several shapes (numpy rules)
std::vector<int64_t> broadcastShape (std::initializer_list<const std::vector<int64_t>*> shapes)
{
    size_t rank = 0;
    for (auto* s : shapes) rank = std::max (rank, s->size());
    std::vector<int64_t> out (rank, 1);
    for (auto* s : shapes)
        for (size_t d = 0; d < s->size(); ++d)
        {
            auto& o = out[rank - s->size() + d];
            const auto v = (*s)[d];
            if (v != 1)
            {
                if (o != 1 && o != v) throw std::runtime_error ("onnx: shapes do not broadcast");
                o = v;
            }
        }
    return out;
}

std::vector<int64_t> broadcastStrides (const std::vector<int64_t>& shape, size_t rank, const std::vector<int64_t>& outShape)
{
    const auto own = stridesOf (shape);
    std::vector<int64_t> s (rank, 0);
    for (size_t d = 0; d < shape.size(); ++d)
    {
        const size_t od = rank - shape.size() + d;
        s[od] = shape[d] == 1 && outShape[od] != 1 ? 0 : own[d];
    }
    return s;
}

template <size_t N, typename Fn>
void forBroadcast (const std::vector<int64_t>& outShape, const std::array<const std::vector<int64_t>*, N>& shapes, Fn&& fn)
{
    const size_t rank = outShape.size();
    std::array<std::vector<int64_t>, N> strides;
    for (size_t k = 0; k < N; ++k) strides[k] = broadcastStrides (*shapes[k], rank, outShape);
    const size_t total = product (outShape);
    std::vector<int64_t> index (rank, 0);
    std::array<int64_t, N> offset {};
    for (size_t n = 0; n < total; ++n)
    {
        fn (n, offset);
        for (int d = (int) rank - 1; d >= 0; --d)
        {
            for (size_t k = 0; k < N; ++k) offset[k] += strides[k][(size_t) d];
            if (++index[(size_t) d] < outShape[(size_t) d]) break;
            for (size_t k = 0; k < N; ++k) offset[k] -= strides[k][(size_t) d] * outShape[(size_t) d];
            index[(size_t) d] = 0;
        }
    }
}

Tensor binary (const Tensor& a, const Tensor& b, const std::function<double (double, double)>& op, bool boolResult = false)
{
    const auto shape = broadcastShape ({ &a.shape, &b.shape });
    const bool ints = boolResult || (a.isInt() && b.isInt());
    Tensor out = ints ? Tensor::ints (shape, std::vector<int64_t> (product (shape))) : Tensor::floats (shape);

    if (! ints && ! a.isInt() && ! b.isInt() && (a.shape == b.shape || b.size() == 1))
    {
        // Fast paths: same shape, or a scalar on the right
        const bool scalar = a.shape != b.shape;
        for (size_t n = 0; n < out.f.size(); ++n)
            out.f[n] = (float) op (a.f[n], b.f[scalar ? 0 : n]);
        return out;
    }

    forBroadcast<2> (shape, { &a.shape, &b.shape }, [&] (size_t n, const std::array<int64_t, 2>& o)
    {
        const double v = op (valueAt (a, (size_t) o[0]), valueAt (b, (size_t) o[1]));
        if (ints) out.i[n] = (int64_t) v; else out.f[n] = (float) v;
    });
    return out;
}

Tensor unary (const Tensor& a, float (*op) (float))
{
    Tensor out = Tensor::floats (a.shape);
    if (a.isInt()) for (size_t n = 0; n < out.f.size(); ++n) out.f[n] = op ((float) a.i[n]);
    else           for (size_t n = 0; n < out.f.size(); ++n) out.f[n] = op (a.f[n]);
    return out;
}

// Copies elements: out[n] = in[map (n)], same type
Tensor gather (const Tensor& in, std::vector<int64_t> shape, const std::function<int64_t (const std::vector<int64_t>&)>& sourceOf,
               float fill = 0.0f)
{
    const size_t total = product (shape);
    Tensor out = in.isInt() ? Tensor::ints (shape, std::vector<int64_t> (total)) : Tensor::floats (shape);
    std::vector<int64_t> index (shape.size(), 0);
    for (size_t n = 0; n < total; ++n)
    {
        const auto src = sourceOf (index);
        if (in.isInt()) out.i[n] = src < 0 ? (int64_t) fill : in.i[(size_t) src];
        else            out.f[n] = src < 0 ? fill : in.f[(size_t) src];
        for (int d = (int) shape.size() - 1; d >= 0; --d)
        {
            if (++index[(size_t) d] < shape[(size_t) d]) break;
            index[(size_t) d] = 0;
        }
    }
    return out;
}

const OnnxLite::Attribute* attr (const OnnxLite::Node& node, const char* name)
{
    const auto it = node.attributes.find (name);
    return it == node.attributes.end() ? nullptr : &it->second;
}

std::vector<int64_t> attrInts (const OnnxLite::Node& node, const char* name, std::vector<int64_t> fallback)
{
    const auto* a = attr (node, name);
    return a != nullptr && ! a->ints.empty() ? a->ints : fallback;
}

int64_t attrInt (const OnnxLite::Node& node, const char* name, int64_t fallback)
{
    const auto* a = attr (node, name);
    return a != nullptr && a->hasInt ? a->i : fallback;
}

//==============================================================================
Tensor conv (const OnnxLite::Node& node, const Tensor& x, const Tensor& w, const Tensor* bias)
{
    if (x.shape.size() != 4 || w.shape.size() != 4) throw std::runtime_error ("onnx: Conv expects 2D");
    if (attrInt (node, "group", 1) != 1) throw std::runtime_error ("onnx: grouped Conv");
    for (auto d : attrInts (node, "dilations", { 1, 1 })) if (d != 1) throw std::runtime_error ("onnx: dilated Conv");
    if (const auto* a = attr (node, "auto_pad"); a != nullptr && a->s != "NOTSET" && a->s != "VALID" && ! a->s.empty())
        throw std::runtime_error ("onnx: auto_pad");

    const auto strides = attrInts (node, "strides", { 1, 1 });
    const auto pads = attrInts (node, "pads", { 0, 0, 0, 0 });
    const int64_t batches = x.shape[0], channels = x.shape[1], H = x.shape[2], W = x.shape[3];
    const int64_t outChannels = w.shape[0], kH = w.shape[2], kW = w.shape[3];
    if (w.shape[1] != channels) throw std::runtime_error ("onnx: Conv channels");
    const int64_t sh = strides[0], sw = strides[1];
    const int64_t oH = (H + pads[0] + pads[2] - kH) / sh + 1;
    const int64_t oW = (W + pads[1] + pads[3] - kW) / sw + 1;

    Tensor out = Tensor::floats ({ batches, outChannels, oH, oW });
    for (int64_t n = 0; n < batches; ++n)
        for (int64_t o = 0; o < outChannels; ++o)
        {
            float* dst = out.f.data() + (size_t) (((n * outChannels) + o) * oH * oW);
            if (bias != nullptr) std::fill (dst, dst + oH * oW, bias->f[(size_t) o]);
            for (int64_t c = 0; c < channels; ++c)
            {
                const float* src = x.f.data() + (size_t) (((n * channels) + c) * H * W);
                for (int64_t i = 0; i < kH; ++i)
                    for (int64_t j = 0; j < kW; ++j)
                    {
                        const float k = w.f[(size_t) (((o * channels + c) * kH + i) * kW + j)];
                        if (k == 0.0f) continue;
                        // Output columns whose input column (ow * sw + j - padLeft) is inside the row
                        const int64_t first = std::max<int64_t> (0, (pads[1] - j + sw - 1) / sw);
                        const int64_t last = std::min<int64_t> (oW, (W - 1 + pads[1] - j) / sw + 1);
                        if (first >= last) continue;
                        for (int64_t oh = 0; oh < oH; ++oh)
                        {
                            const int64_t ih = oh * sh + i - pads[0];
                            if (ih < 0 || ih >= H) continue;
                            const float* row = src + ih * W + (j - pads[1]);
                            float* target = dst + oh * oW;
                            if (sw == 1)
                                for (int64_t ow = first; ow < last; ++ow) target[ow] += k * row[ow];
                            else
                                for (int64_t ow = first; ow < last; ++ow) target[ow] += k * row[ow * sw];
                        }
                    }
            }
        }
    return out;
}

Tensor pad (const OnnxLite::Node& node, const Tensor& x, const Tensor& pads, const Tensor* value)
{
    const auto p = intValues (pads);
    const size_t rank = x.shape.size();
    if (p.size() != 2 * rank) throw std::runtime_error ("onnx: Pad rank");
    const auto* modeAttr = attr (node, "mode");
    const std::string mode = modeAttr != nullptr ? modeAttr->s : "constant";
    if (mode != "constant" && mode != "reflect") throw std::runtime_error ("onnx: Pad mode " + mode);
    const float fill = value != nullptr && value->size() > 0 ? (float) valueAt (*value, 0) : 0.0f;

    std::vector<int64_t> shape (rank);
    for (size_t d = 0; d < rank; ++d) shape[d] = x.shape[d] + p[d] + p[d + rank];
    const auto strides = stridesOf (x.shape);
    const bool reflect = mode == "reflect";
    return gather (x, shape, [&] (const std::vector<int64_t>& index) -> int64_t
    {
        int64_t offset = 0;
        for (size_t d = 0; d < rank; ++d)
        {
            int64_t k = index[d] - p[d];
            const int64_t L = x.shape[d];
            if (k < 0 || k >= L)
            {
                if (! reflect || L < 2) return -1;
                while (k < 0 || k >= L) k = k < 0 ? -k : 2 * (L - 1) - k;
            }
            offset += k * strides[d];
        }
        return offset;
    }, fill);
}

Tensor slice (const Tensor& x, const std::vector<const Tensor*>& in)
{
    const auto starts = intValues (*in[1]), ends = intValues (*in[2]);
    std::vector<int64_t> axes, steps;
    if (in.size() > 3 && in[3] != nullptr) axes = intValues (*in[3]);
    else { axes.resize (starts.size()); std::iota (axes.begin(), axes.end(), 0); }
    if (in.size() > 4 && in[4] != nullptr) steps = intValues (*in[4]);
    else steps.assign (starts.size(), 1);

    const size_t rank = x.shape.size();
    std::vector<int64_t> begin (rank, 0), step (rank, 1), shape = x.shape;
    for (size_t k = 0; k < starts.size(); ++k)
    {
        const auto d = (size_t) normAxis (axes[k], rank);
        const int64_t L = x.shape[d], s = steps[k];
        if (s == 0) throw std::runtime_error ("onnx: Slice step 0");
        int64_t a = starts[k], b = ends[k];
        if (a < 0) a += L;
        if (b < 0 && b > std::numeric_limits<int64_t>::min() / 2) b += L;
        if (s > 0) { a = std::clamp<int64_t> (a, 0, L); b = std::clamp<int64_t> (b, 0, L); }
        else       { a = std::clamp<int64_t> (a, 0, L - 1); b = std::clamp<int64_t> (b, -1, L - 1); }
        begin[d] = a;
        step[d] = s;
        shape[d] = s > 0 ? std::max<int64_t> (0, (b - a + s - 1) / s) : std::max<int64_t> (0, (a - b - s - 1) / -s);
    }
    const auto strides = stridesOf (x.shape);
    return gather (x, shape, [&] (const std::vector<int64_t>& index)
    {
        int64_t offset = 0;
        for (size_t d = 0; d < rank; ++d) offset += (begin[d] + index[d] * step[d]) * strides[d];
        return offset;
    });
}

Tensor transpose (const OnnxLite::Node& node, const Tensor& x)
{
    const size_t rank = x.shape.size();
    std::vector<int64_t> perm (rank);
    for (size_t d = 0; d < rank; ++d) perm[d] = (int64_t) (rank - 1 - d);
    perm = attrInts (node, "perm", perm);
    std::vector<int64_t> shape (rank);
    for (size_t d = 0; d < rank; ++d) shape[d] = x.shape[(size_t) perm[d]];
    const auto strides = stridesOf (x.shape);
    return gather (x, shape, [&] (const std::vector<int64_t>& index)
    {
        int64_t offset = 0;
        for (size_t d = 0; d < rank; ++d) offset += index[d] * strides[(size_t) perm[d]];
        return offset;
    });
}

Tensor concat (const OnnxLite::Node& node, const std::vector<const Tensor*>& in)
{
    const size_t rank = in[0]->shape.size();
    const auto axis = (size_t) normAxis (attrInt (node, "axis", 0), rank);
    auto shape = in[0]->shape;
    shape[axis] = 0;
    bool ints = true;
    for (auto* t : in) { shape[axis] += t->shape[axis]; ints = ints && t->isInt(); }

    Tensor out = ints ? Tensor::ints (shape, std::vector<int64_t> (product (shape))) : Tensor::floats (shape);
    // Blocks: outer = dims before the axis, inner = dims after it
    size_t outer = 1, inner = 1;
    for (size_t d = 0; d < axis; ++d) outer *= (size_t) shape[d];
    for (size_t d = axis + 1; d < rank; ++d) inner *= (size_t) shape[d];
    size_t at = 0;
    for (auto* t : in)
    {
        const size_t block = (size_t) t->shape[axis] * inner;
        for (size_t o = 0; o < outer; ++o)
            for (size_t k = 0; k < block; ++k)
            {
                const size_t dst = o * (size_t) shape[axis] * inner + at + k, src = o * block + k;
                if (ints) out.i[dst] = t->i[src];
                else out.f[dst] = t->isInt() ? (float) t->i[src] : t->f[src];
            }
        at += block;
    }
    return out;
}

Tensor reshaped (const Tensor& x, std::vector<int64_t> shape)
{
    Tensor out = x;
    out.shape = std::move (shape);
    if (product (out.shape) != x.size()) throw std::runtime_error ("onnx: bad reshape");
    return out;
}

Tensor reduce (const OnnxLite::Node& node, const std::vector<const Tensor*>& in, int kind)   // 0 max, 1 min, 2 sum
{
    const Tensor& x = *in[0];
    const size_t rank = x.shape.size();
    std::vector<int64_t> axes = attrInts (node, "axes", {});
    if (axes.empty() && in.size() > 1 && in[1] != nullptr) axes = intValues (*in[1]);
    const bool keep = attrInt (node, "keepdims", 1) != 0;
    std::vector<bool> reduced (rank, axes.empty() && attrInt (node, "noop_with_empty_axes", 0) == 0);
    for (auto a : axes) reduced[(size_t) normAxis (a, rank)] = true;

    std::vector<int64_t> keptShape (rank), shape;
    for (size_t d = 0; d < rank; ++d)
    {
        keptShape[d] = reduced[d] ? 1 : x.shape[d];
        if (keep || ! reduced[d]) shape.push_back (keptShape[d]);
    }
    const size_t count = product (keptShape);
    std::vector<double> acc (count, kind == 0 ? -std::numeric_limits<double>::infinity()
                                    : kind == 1 ? std::numeric_limits<double>::infinity() : 0.0);
    const auto keptStrides = stridesOf (keptShape);
    std::vector<int64_t> index (rank, 0);
    for (size_t n = 0; n < x.size(); ++n)
    {
        size_t target = 0;
        for (size_t d = 0; d < rank; ++d) if (! reduced[d]) target += (size_t) (index[d] * keptStrides[d]);
        const double v = valueAt (x, n);
        auto& a = acc[target];
        a = kind == 0 ? std::max (a, v) : kind == 1 ? std::min (a, v) : a + v;
        for (int d = (int) rank - 1; d >= 0; --d)
        {
            if (++index[(size_t) d] < x.shape[(size_t) d]) break;
            index[(size_t) d] = 0;
        }
    }
    Tensor out = Tensor::floats (shape);
    for (size_t n = 0; n < count; ++n) out.f[n] = (float) acc[n];
    return out;
}
} // namespace

//==============================================================================
size_t Tensor::size() const { return product (shape); }

Tensor Tensor::floats (std::vector<int64_t> s, std::vector<float> values)
{
    Tensor t;
    t.type = Type::float32;
    t.shape = std::move (s);
    t.f = values.empty() ? std::vector<float> (product (t.shape), 0.0f) : std::move (values);
    return t;
}

Tensor Tensor::ints (std::vector<int64_t> s, std::vector<int64_t> values)
{
    Tensor t;
    t.type = Type::int64;
    t.shape = std::move (s);
    t.i = std::move (values);
    return t;
}

OnnxLite::OnnxLite (const void* data, size_t size)
{
    Reader model { (const uint8_t*) data, (const uint8_t*) data + size };
    Reader graph { nullptr, nullptr };
    while (! model.done())
        if (const auto f = model.next(); f.number == 7) graph = f.bytes;
    if (graph.p == nullptr) throw std::runtime_error ("onnx: no graph");

    std::map<std::string, int> slots;
    auto slotOf = [&] (const std::string& name)
    {
        const auto it = slots.find (name);
        if (it != slots.end()) return it->second;
        slots[name] = numSlots;
        return numSlots++;
    };

    std::vector<std::pair<std::string, Tensor>> initializers;
    std::vector<std::string> inputNames;
    while (! graph.done())
    {
        const auto f = graph.next();
        if (f.number == 1)
        {
            Node node;
            auto r = f.bytes;
            while (! r.done())
            {
                const auto g = r.next();
                if (g.number == 1) { const auto s = g.bytes.string(); node.inputs.push_back (s.empty() ? -1 : slotOf (s)); }
                else if (g.number == 2) node.outputs.push_back (slotOf (g.bytes.string()));
                else if (g.number == 4) node.op = g.bytes.string();
                else if (g.number == 5)
                {
                    std::string name;
                    Attribute a;
                    auto ar = g.bytes;
                    while (! ar.done())
                    {
                        const auto h = ar.next();
                        switch (h.number)
                        {
                            case 1: name = h.bytes.string(); break;
                            case 2: a.f = asFloat (h.value); break;
                            case 3: a.i = (int64_t) h.value; a.hasInt = true; break;
                            case 4: a.s = h.bytes.string(); break;
                            case 7: readFloats (h, a.floats); break;
                            case 8: readInts (h, a.ints); break;
                            default: break;
                        }
                    }
                    node.attributes[name] = a;
                }
            }
            nodes.push_back (std::move (node));
        }
        else if (f.number == 5)
        {
            std::string name;
            auto t = readTensor (f.bytes, name);
            initializers.emplace_back (name, std::move (t));
        }
        else if (f.number == 11 || f.number == 12)
        {
            auto r = f.bytes;
            while (! r.done())
                if (const auto g = r.next(); g.number == 1)
                    (f.number == 11 ? inputNames : outputs).push_back (g.bytes.string());
        }
    }

    constants.resize ((size_t) numSlots + initializers.size());
    for (auto& [name, tensor] : initializers)
    {
        const int s = slotOf (name);
        if ((size_t) s >= constants.size()) constants.resize ((size_t) s + 1);
        constants[(size_t) s] = std::make_shared<const Tensor> (std::move (tensor));
    }
    for (const auto& name : inputNames)
        if (const int s = slotOf (name); (size_t) s >= constants.size() || constants[(size_t) s] == nullptr)
        {
            inputSlot = s;
            break;
        }
    for (const auto& name : outputs) outputSlots.push_back (slotOf (name));
    constants.resize ((size_t) numSlots);
    if (inputSlot < 0 || outputSlots.empty()) throw std::runtime_error ("onnx: no input or output");

    // Free each intermediate value after its last reader
    std::vector<int> lastUse ((size_t) numSlots, -1);
    for (int n = 0; n < (int) nodes.size(); ++n)
        for (int s : nodes[(size_t) n].inputs)
            if (s >= 0) lastUse[(size_t) s] = n;
    for (int s : outputSlots) lastUse[(size_t) s] = -1;
    for (int s = 0; s < numSlots; ++s)
        if (lastUse[(size_t) s] >= 0 && constants[(size_t) s] == nullptr)
            nodes[(size_t) lastUse[(size_t) s]].freeAfter.push_back (s);
}

std::vector<Tensor> OnnxLite::run (const Tensor& input) const
{
    std::vector<std::shared_ptr<const Tensor>> values (constants);
    values[(size_t) inputSlot] = std::make_shared<const Tensor> (input);

    for (const auto& node : nodes)
    {
        std::vector<const Tensor*> in;
        for (int s : node.inputs)
        {
            if (s >= 0 && values[(size_t) s] == nullptr) throw std::runtime_error ("onnx: value used before it is set (" + node.op + ")");
            in.push_back (s >= 0 ? values[(size_t) s].get() : nullptr);
        }
        const auto& op = node.op;
        const Tensor& x = *in[0];
        Tensor out;

        if (op == "Conv")             out = conv (node, x, *in[1], in.size() > 2 ? in[2] : nullptr);
        else if (op == "Add")         out = binary (x, *in[1], [] (double a, double b) { return a + b; });
        else if (op == "Sub")         out = binary (x, *in[1], [] (double a, double b) { return a - b; });
        else if (op == "Mul")         out = binary (x, *in[1], [] (double a, double b) { return a * b; });
        else if (op == "Div")         out = binary (x, *in[1], [] (double a, double b) { return a / b; });
        else if (op == "Equal")       out = binary (x, *in[1], [] (double a, double b) { return a == b ? 1.0 : 0.0; }, true);
        else if (op == "Neg")         out = x.isInt() ? binary (x, Tensor::ints ({}, { -1 }), [] (double a, double b) { return a * b; })
                                                      : unary (x, [] (float v) { return -v; });
        else if (op == "Relu")        out = unary (x, [] (float v) { return v > 0.0f ? v : 0.0f; });
        else if (op == "Sigmoid")     out = unary (x, [] (float v) { return 1.0f / (1.0f + std::exp (-v)); });
        else if (op == "Sqrt")        out = unary (x, [] (float v) { return std::sqrt (v); });
        else if (op == "Log")         out = unary (x, [] (float v) { return std::log (v); });
        else if (op == "Pad")         out = pad (node, x, *in[1], in.size() > 2 ? in[2] : nullptr);
        else if (op == "Slice")       out = slice (x, in);
        else if (op == "Transpose")   out = transpose (node, x);
        else if (op == "Concat")      out = concat (node, in);
        else if (op == "ReduceMax")   out = reduce (node, in, 0);
        else if (op == "ReduceMin")   out = reduce (node, in, 1);
        else if (op == "ReduceSum")   out = reduce (node, in, 2);
        else if (op == "Shape")       out = Tensor::ints ({ (int64_t) x.shape.size() }, x.shape);
        else if (op == "Reshape")
        {
            auto shape = intValues (*in[1]);
            int64_t known = 1;
            int inferred = -1;
            for (size_t d = 0; d < shape.size(); ++d)
            {
                if (shape[d] == 0) shape[d] = x.shape[d];
                if (shape[d] == -1) inferred = (int) d;
                else known *= shape[d];
            }
            if (inferred >= 0) shape[(size_t) inferred] = (int64_t) x.size() / std::max<int64_t> (1, known);
            out = reshaped (x, shape);
        }
        else if (op == "Unsqueeze" || op == "Squeeze")
        {
            std::vector<int64_t> axes = in.size() > 1 && in[1] != nullptr ? intValues (*in[1]) : attrInts (node, "axes", {});
            auto shape = x.shape;
            if (op == "Unsqueeze")
            {
                const size_t rank = shape.size() + axes.size();
                for (auto& a : axes) a = normAxis (a, rank);
                std::sort (axes.begin(), axes.end());
                for (auto a : axes) shape.insert (shape.begin() + a, 1);
            }
            else
            {
                std::vector<int64_t> kept;
                for (auto& a : axes) a = normAxis (a, shape.size());
                for (size_t d = 0; d < shape.size(); ++d)
                {
                    const bool listed = std::find (axes.begin(), axes.end(), (int64_t) d) != axes.end();
                    if (axes.empty() ? shape[d] != 1 : ! listed) kept.push_back (shape[d]);
                }
                shape = kept;
            }
            out = reshaped (x, shape);
        }
        else if (op == "Cast")
        {
            const auto to = attrInt (node, "to", 1);
            if (to == 1)
            {
                out = Tensor::floats (x.shape);
                for (size_t n = 0; n < out.f.size(); ++n) out.f[n] = (float) valueAt (x, n);
            }
            else
            {
                out = Tensor::ints (x.shape, std::vector<int64_t> (x.size()));
                for (size_t n = 0; n < out.i.size(); ++n)
                    out.i[n] = to == 9 ? (valueAt (x, n) != 0.0 ? 1 : 0) : (int64_t) valueAt (x, n);
            }
        }
        else if (op == "Where")
        {
            const Tensor &a = *in[1], &b = *in[2];
            const auto shape = broadcastShape ({ &x.shape, &a.shape, &b.shape });
            out = Tensor::floats (shape);
            forBroadcast<3> (shape, { &x.shape, &a.shape, &b.shape }, [&] (size_t n, const std::array<int64_t, 3>& o)
            {
                out.f[n] = (float) (valueAt (x, (size_t) o[0]) != 0.0 ? valueAt (a, (size_t) o[1]) : valueAt (b, (size_t) o[2]));
            });
        }
        else
            throw std::runtime_error ("onnx: unsupported operator " + op);

        values[(size_t) node.outputs[0]] = std::make_shared<const Tensor> (std::move (out));
        for (int s : node.freeAfter) values[(size_t) s].reset();
    }

    std::vector<Tensor> result;
    for (int s : outputSlots) result.push_back (*values[(size_t) s]);
    return result;
}
} // namespace swell::capture
