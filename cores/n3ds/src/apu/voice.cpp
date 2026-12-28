#include "apu/voice.hpp"

#include <algorithm>

namespace ravenemu::n3ds {

namespace {

AdpcmHistory history(const SoundWords& fields, std::size_t offset) {
    // Le premier mot répète l'en-tête de la trame, qui est aussi dans le tampon.
    return {fields.signed_half(offset + 2), fields.signed_half(offset + 4)};
}

template <std::size_t Count>
std::array<std::int16_t, Count> halves(const SoundWords& fields, std::size_t offset) {
    std::array<std::int16_t, Count> values{};
    for (std::size_t index = 0; index < Count; ++index) values[index] = fields.signed_half(offset + index * 2);
    return values;
}

// Un réglage abîmé ne doit ni figer l'hôte, ni donner un son infini.
std::uint64_t fixed_rate(float value) noexcept {
    constexpr float fastest = 64;
    if (!(value > 0)) return 0;
    return static_cast<std::uint64_t>(static_cast<double>(std::min(value, fastest)) * 4'294'967'296.0);
}

} // namespace

void Voice::configure(SoundWords fields, SoundWords coefficients) {
    const auto changes = fields.word(voice_field::changes);
    if (changes == 0) return;
    fields.set_word(voice_field::changes, 0);
    if ((changes & voice_change::reset) != 0) reset();
    if ((changes & voice_change::generation) != 0) {
        // Le programme oublie ses tampons : ceux d'avant ne doivent plus se jouer.
        generation_ = fields.half(voice_field::generation);
        queue_.clear();
        restart();
    }
    if ((changes & voice_change::coefficients) != 0) queue_.set_coefficients(halves<16>(coefficients, 0));
    configure_sound(fields, changes);
    configure_buffers(fields, changes);
    if ((changes & voice_change::playing) != 0) playing_ = (fields.half(voice_field::playing) & 0xffU) != 0;
}

void Voice::configure_sound(const SoundWords& fields, std::uint32_t changes) {
    if ((changes & voice_change::rate) != 0) rate_ = fixed_rate(fields.real(voice_field::rate));
    if ((changes & voice_change::interpolation) != 0)
        interpolation_ = static_cast<Interpolation>(std::min<unsigned>(fields.byte(voice_field::interpolation), 2));
    if ((changes & voice_change::direct_volumes) != 0)
        for (std::size_t speaker = 0; speaker < volumes_.size(); ++speaker)
            volumes_[speaker] = bounded_volume(fields.real(voice_field::volumes + speaker * 4));
    if ((changes & voice_change::simple_filter) != 0) filter_.set_simple(halves<2>(fields, voice_field::simple_filter));
    if ((changes & voice_change::second_order_filter) != 0) filter_.set_second_order(halves<5>(fields, voice_field::second_order_filter));
    if ((changes & voice_change::filters) != 0) {
        const auto enabled = fields.half(voice_field::filters);
        filter_.enable((enabled & 1U) != 0, (enabled & 2U) != 0);
    }
}

void Voice::configure_buffers(SoundWords& fields, std::uint32_t changes) {
    if ((changes & (voice_change::format | voice_change::first_buffer)) != 0) queue_.set_format(fields.half(voice_field::format));
    if ((changes & voice_change::first_buffer) != 0) {
        const auto options = fields.half(voice_field::first_options);
        SampleBuffer buffer{fields.swapped(voice_field::first_buffer), fields.swapped(voice_field::first_buffer + 4), {},
                            (options & 2U) != 0, fields.half(voice_field::first_id)};
        if ((options & 1U) != 0) buffer.history = history(fields, voice_field::first_history);
        // À la suite d'un son qui vient de finir, il s'enchaîne sans coupure.
        if (!queue_.empty()) restart();
        queue_.start(buffer);
    }
    if ((changes & voice_change::queue) == 0) return;
    const auto added = fields.half(voice_field::new_buffers);
    fields.set_half(voice_field::new_buffers, 0);
    for (std::size_t index = 0; index < 4; ++index) {
        if ((added >> index & 1U) == 0) continue;
        const auto entry = fields.part(voice_field::buffers + index * buffer_field::size, buffer_field::size);
        SampleBuffer buffer{entry.swapped(buffer_field::address), entry.swapped(buffer_field::count), {},
                            entry.byte(buffer_field::looping) != 0, entry.half(buffer_field::id)};
        if (entry.byte(buffer_field::has_history) != 0) buffer.history = history(entry, buffer_field::history);
        queue_.add(buffer);
    }
}

void Voice::reset() {
    queue_.clear();
    restart();
    filter_ = {};
    volumes_ = {};
    rate_ = normal_rate;
    interpolation_ = Interpolation::smooth;
    playing_ = false;
}

void Voice::restart() noexcept {
    filled_ = false;
    phase_ = 0;
    silent_steps_ = 0;
    window_ = {};
    filter_.clear();
}

void Voice::step() {
    const auto sample = queue_.next();
    silent_steps_ = sample ? std::uint8_t{0} : static_cast<std::uint8_t>(silent_steps_ + 1);
    window_ = {window_[1], window_[2], window_[3], sample.value_or(StereoSample{})};
}

// La console lisse avec une table qui n'est pas documentée : une courbe par quatre
// points (Catmull-Rom) la remplace.
StereoSample Voice::interpolated() const noexcept {
    if (interpolation_ == Interpolation::none) return window_[1];
    const auto x = static_cast<float>(phase_ >> 8U) / 16'777'216.0F;
    const auto between = [&](std::int16_t a, std::int16_t b, std::int16_t c, std::int16_t d) {
        const auto before = static_cast<float>(a), left = static_cast<float>(b), right = static_cast<float>(c), next = static_cast<float>(d);
        auto value = left + (right - left) * x;
        if (interpolation_ == Interpolation::smooth)
            value = left + 0.5F * x * (right - before + x * (2 * before - 5 * left + 4 * right - next + x * (3 * (left - right) + next - before)));
        return static_cast<std::int16_t>(std::clamp(value, -32768.0F, 32767.0F));
    };
    return {between(window_[0].left, window_[1].left, window_[2].left, window_[3].left),
            between(window_[0].right, window_[1].right, window_[2].right, window_[3].right)};
}

void Voice::render(SpeakerFrame& output) {
    if (!playing_ || (queue_.empty() && !filled_)) return;
    if (!filled_) {
        for (int index = 0; index < 3; ++index) step();
        filled_ = true;
    }
    for (auto& speakers : output) {
        // Les trois derniers échantillons sont encore dans la fenêtre quand les tampons finissent.
        if (silent_steps_ >= 3) {
            playing_ = false;
            restart();
            return;
        }
        const auto sample = interpolated();
        const auto left = static_cast<float>(filter_.apply(0, sample.left));
        const auto right = static_cast<float>(filter_.apply(1, sample.right));
        for (std::size_t speaker = 0; speaker < speakers.size(); ++speaker)
            speakers[speaker] += (speaker % 2 == 0 ? left : right) * volumes_[speaker];
        const auto position = phase_ + rate_;
        phase_ = static_cast<std::uint32_t>(position);
        for (auto count = position >> 32U; count != 0; --count) step();
    }
}

void Voice::write_status(SoundWords status) {
    const auto id = queue_.current_id();
    written_moves_ = queue_.moves();
    const auto moved = written_moves_ != read_moves_;
    status.set_half(voice_status::flags, static_cast<std::uint16_t>((playing_ ? voice_status::playing : 0U) | (moved ? voice_status::moved : 0U)));
    status.set_half(voice_status::generation, generation_);
    status.set_swapped(voice_status::position, queue_.position());
    status.set_half(voice_status::current_id, id);
    status.set_half(voice_status::last_id, queue_.last_id());
}

} // namespace ravenemu::n3ds
