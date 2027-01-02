#pragma once

#include "ppu/geometry/vertex.hpp"
#include "ppu/memory_uses.hpp"

#include <array>
#include <cstdint>

// Triangles formés par une suite de sommets.
namespace ravenemu::n3ds {

class TriangleTarget {
public:
    virtual ~TriangleTarget() = default;
    // Un tracé commence, dont les sommets viennent de ces zones de mémoire.
    virtual void begin(const MemoryUses& vertices) = 0;
    // Le tracé commencé ne change pas ses propres sommets : ils peuvent se lire d'avance.
    [[nodiscard]] virtual bool keeps_vertices() = 0;
    virtual void triangle(const Vertex& a, const Vertex& b, const Vertex& c) = 0;
};

enum class Primitive : std::uint8_t { triangles, strip, fan, geometry };

class PrimitiveAssembler {
public:
    explicit PrimitiveAssembler(TriangleTarget& target) : target_(target) {}

    void restart() noexcept {
        count_ = 0;
        reversed_ = false;
    }
    void push(const Vertex& vertex, Primitive primitive) {
        if (count_ < 2) {
            kept_[count_++] = vertex;
            return;
        }
        // Un triangle sur deux d'une bande tourne dans l'autre sens.
        if (reversed_ && primitive == Primitive::strip) target_.triangle(kept_[1], kept_[0], vertex);
        else target_.triangle(kept_[0], kept_[1], vertex);
        switch (primitive) {
        case Primitive::strip:
            kept_[0] = kept_[1];
            kept_[1] = vertex;
            reversed_ = !reversed_;
            return;
        case Primitive::fan: kept_[1] = vertex; return;
        default: count_ = 0;
        }
    }

    template <class Archive>
    void serialize(Archive& archive) {
        archive(kept_, count_, reversed_);
        archive.require(count_ <= kept_.size());
    }

private:
    TriangleTarget& target_;
    std::array<Vertex, 2> kept_{};
    std::uint32_t count_{};
    bool reversed_{};
};

} // namespace ravenemu::n3ds
