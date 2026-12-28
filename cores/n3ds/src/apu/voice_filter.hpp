#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

// Les deux filtres d'une voix, dans l'ordre où elle les traverse. Les coefficients
// sont ceux que le programme écrit, en virgule fixe.
namespace ravenemu::n3ds {

class VoiceFilter {
public:
    void set_simple(const std::array<std::int16_t, 2>& values) noexcept { simple_ = values; }
    void set_second_order(const std::array<std::int16_t, 5>& values) noexcept { second_order_ = values; }
    void enable(bool simple, bool second_order) noexcept {
        simple_enabled_ = simple;
        second_order_enabled_ = second_order;
    }
    void clear() noexcept { channels_ = {}; }

    [[nodiscard]] std::int16_t apply(std::size_t channel, std::int16_t input) noexcept {
        auto& [output, inputs, outputs] = channels_[channel];
        if (simple_enabled_) {
            output = limit((simple_[0] * std::int64_t{input} + simple_[1] * std::int64_t{output}) >> 15U);
            input = output;
        }
        if (second_order_enabled_) {
            const auto sum = second_order_[4] * std::int64_t{input} + second_order_[3] * std::int64_t{inputs[0]} +
                             second_order_[2] * std::int64_t{inputs[1]} + second_order_[1] * std::int64_t{outputs[0]} +
                             second_order_[0] * std::int64_t{outputs[1]};
            inputs = {input, inputs[0]};
            outputs = {limit(sum >> 14U), outputs[0]};
            input = outputs[0];
        }
        return input;
    }

    template <class Archive>
    void serialize(Archive& archive) { archive(simple_, second_order_, simple_enabled_, second_order_enabled_, channels_); }

private:
    struct Channel {
        template <class Archive>
        void serialize(Archive& archive) { archive(output, inputs, outputs); }
        std::int16_t output{};                    // du filtre simple
        std::array<std::int16_t, 2> inputs{};     // les deux derniers, du second
        std::array<std::int16_t, 2> outputs{};
    };
    static std::int16_t limit(std::int64_t value) noexcept {
        return static_cast<std::int16_t>(std::clamp<std::int64_t>(value, -0x8000, 0x7fff));
    }

    std::array<std::int16_t, 2> simple_{};
    std::array<std::int16_t, 5> second_order_{};
    bool simple_enabled_{};
    bool second_order_enabled_{};
    std::array<Channel, 2> channels_{};
};

} // namespace ravenemu::n3ds
