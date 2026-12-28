#include "services/video_conversion_service.hpp"

#include "services/request.hpp"

#include <bit>

namespace ravenemu::n3ds {

namespace {

constexpr Result refused(std::uint32_t description) noexcept {
    return result::make(result::Level::usage, result::Summary::invalid_argument, result::Module::cam, description);
}

} // namespace

Result VideoConversionService::set_input(std::uint32_t format) {
    if (format > static_cast<std::uint32_t>(YuvFormat::packed_422)) return refused(result::invalid_enum_value);
    conversion_.input = static_cast<YuvFormat>(format);
    return result::success;
}

Result VideoConversionService::set_output(std::uint32_t format) {
    if (format > 3) return refused(result::invalid_enum_value);
    conversion_.output = static_cast<std::uint8_t>(format);
    return result::success;
}

Result VideoConversionService::set_rotation(std::uint32_t rotation) {
    if (rotation > 3) return refused(result::invalid_enum_value);
    conversion_.rotation = static_cast<std::uint8_t>(rotation);
    return result::success;
}

Result VideoConversionService::set_alignment(std::uint32_t alignment) {
    if (alignment > 1) return refused(result::invalid_enum_value);
    conversion_.tiled = alignment != 0;
    return result::success;
}

Result VideoConversionService::set_width(std::uint32_t width) {
    if (width == 0 || width > YuvConversion::largest_width || width % 8U != 0) return refused(result::out_of_range_value);
    conversion_.width = width;
    return result::success;
}

Result VideoConversionService::set_lines(std::uint32_t lines) {
    if (lines == 0 || lines > 1024) return refused(result::out_of_range_value);
    conversion_.lines = lines;
    return result::success;
}

Result VideoConversionService::set_standard(std::uint32_t number) {
    if (number >= yuv_standard_count) return refused(result::invalid_enum_value);
    conversion_.coefficients = yuv_standard(number);
    return result::success;
}

// Tous les réglages en trois mots ; le premier refusé arrête la suite.
Result VideoConversionService::set_everything(const Request& request) {
    const auto formats = request.word(1), size = request.word(2), color = request.word(3);
    for (const auto answer : {set_input(formats & 0xffU), set_output(formats >> 8U & 0xffU), set_rotation(formats >> 16U & 0xffU),
                              set_alignment(formats >> 24U), set_width(size & 0xffffU), set_lines(size >> 16U), set_standard(color & 0xffU)})
        if (result::failed(answer)) return answer;
    alpha_ = static_cast<std::uint16_t>(color >> 16U);
    return result::success;
}

// La conversion est finie aussitôt : l'événement est levé avant que le programme ne l'attende.
void VideoConversionService::start() {
    conversion_.alpha = static_cast<std::uint8_t>(alpha_);
    if (!convert_yuv(kernel_.memory.space(), conversion_, transfers_)) kernel_.log("y2r:u : image incomplète");
    if (signals_) kernel_.signal(*finished_);
}

void VideoConversionService::handle(Request& request) {
    const auto value = request.word(1);
    const auto answer = [&request](std::uint32_t state) {
        request.reply(result::success, 2);
        request.set(2, state);
    };
    const auto done = [&request] { request.reply(result::success); };
    const auto coefficients = [&request](const YuvCoefficients& from) {
        request.reply(result::success, 5);
        const auto words = std::bit_cast<std::array<std::uint32_t, 4>>(from);
        for (unsigned index = 0; index < words.size(); ++index) request.set(2 + index, words[index]);
    };
    const auto transfer = [&request] {
        return GappedTransfer{request.word(1), request.word(2), request.word(3) & 0xffffU, static_cast<std::int16_t>(request.word(4))};
    };
    switch (request.command()) {
    case 0x01: return request.reply(set_input(value));  // SetInputFormat, puis chaque réglage et sa lecture
    case 0x02: return answer(static_cast<std::uint32_t>(conversion_.input));
    case 0x03: return request.reply(set_output(value));  // SetOutputFormat
    case 0x04: return answer(conversion_.output);
    case 0x05: return request.reply(set_rotation(value));  // SetRotation
    case 0x06: return answer(conversion_.rotation);
    case 0x07: return request.reply(set_alignment(value));  // SetBlockAlignment
    case 0x08: return answer(conversion_.tiled);
    case 0x09: dithers_in_space_ = (value & 0xffU) != 0; return done();  // SetSpacialDithering
    case 0x0a: return answer(dithers_in_space_);
    case 0x0b: dithers_in_time_ = (value & 0xffU) != 0; return done();  // SetTemporalDithering
    case 0x0c: return answer(dithers_in_time_);
    case 0x0d: signals_ = (value & 0xffU) != 0; return done();  // SetTransferEndInterrupt
    case 0x0e: return answer(signals_);
    case 0x0f:  // GetTransferEndEvent
        request.reply(result::success, 1, 2);
        return request.set_handles(2, {finished_});
    case 0x10: transfers_.y = transfer(); return done();  // SetSendingY, U, V, YUYV
    case 0x11: transfers_.u = transfer(); return done();
    case 0x12: transfers_.v = transfer(); return done();
    case 0x13: transfers_.packed = transfer(); return done();
    case 0x14: case 0x15: case 0x16: case 0x17:  // IsDoneSending
    case 0x19: return answer(1);                 // IsDoneReceiving
    case 0x18: transfers_.output = transfer(); return done();  // SetReceiving
    case 0x1a: return request.reply(set_width(value & 0xffffU));  // SetInputLineWidth
    case 0x1b: return answer(conversion_.width);
    case 0x1c: return request.reply(set_lines(value & 0xffffU));  // SetInputLines
    case 0x1d: return answer(conversion_.lines);
    case 0x1e:  // SetCoefficients
        conversion_.coefficients = std::bit_cast<YuvCoefficients>(std::array{request.word(1), request.word(2), request.word(3), request.word(4)});
        return done();
    case 0x1f: return coefficients(conversion_.coefficients);
    case 0x20: return request.reply(set_standard(value));  // SetStandardCoefficient
    case 0x21:                                             // GetStandardCoefficient
        return value < yuv_standard_count ? coefficients(yuv_standard(value)) : request.reply(refused(result::invalid_enum_value));
    case 0x22: alpha_ = static_cast<std::uint16_t>(value); return done();  // SetAlpha
    case 0x23: return answer(alpha_);
    case 0x24:  // SetDitheringWeightParams
        for (unsigned index = 0; index < dithering_.size(); ++index) dithering_[index] = request.word(1 + index);
        return done();
    case 0x25: {  // GetDitheringWeightParams
        const auto weights = dithering_;
        request.reply(result::success, 9);
        for (unsigned index = 0; index < weights.size(); ++index) request.set(2 + index, weights[index]);
        return;
    }
    case 0x26: start(); return done();  // StartConversion
    case 0x27: return done();           // StopConversion
    case 0x28: return answer(0);        // IsBusyConversion
    case 0x29: return request.reply(set_everything(request));  // SetConversionParams
    case 0x2a: return answer(1);                               // PingProcess
    case 0x2b: conversion_ = {}; transfers_ = {}; signals_ = true; return done();  // DriverInitialize
    case 0x2c: return done();                                                      // DriverFinalize
    default: return request.unsupported("y2r:u");
    }
}

} // namespace ravenemu::n3ds
