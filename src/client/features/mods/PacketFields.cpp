#include "client/features/mods/PacketFields.hpp"
#include "network/Stream.hpp"
#include "protocol/PacketVisit.hpp"
#include "util/Strings.hpp"
#include "util/Utf8.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <glaze/glaze.hpp>
#include <limits>
#include <type_traits>
#include <utility>
#include <variant>

namespace perlin::mods::packets {
    namespace {
        constexpr size_t kMaxFields = 100000;
        constexpr size_t kMaxElements = 65536;
        constexpr std::string_view kInner = "inner"; // a value of several kinds inside another

        template <class T, template <class...> class Of> constexpr bool kIs = false;
        template <template <class...> class Of, class... Args> constexpr bool kIs<Of<Args...>, Of> = true;
        template <class T> constexpr bool kIsArray = false;
        template <class T, size_t N> constexpr bool kIsArray<std::array<T, N>> = true;

        template <class T> constexpr bool kIsBytes = false;
        template <> constexpr bool kIsBytes<std::vector<uint8_t>> = true;
        template <> constexpr bool kIsBytes<std::vector<int8_t>> = true;

        template <class T> consteval const char* NumberName() {
            if constexpr (std::is_same_v<T, float>)
                return "f32";
            else if constexpr (std::is_same_v<T, double>)
                return "f64";
            else {
                constexpr std::array names{"i8", "u8", "i16", "u16", "i32", "u32", "i64", "u64"};
                return names[static_cast<size_t>(std::countr_zero(sizeof(T))) * 2 + std::is_unsigned_v<T>];
            }
        }

        std::string Hex(const void* data, size_t size) {
            constexpr char digits[] = "0123456789abcdef";
            const auto* bytes = static_cast<const uint8_t*>(data);
            std::string out(size * 2, '0');
            for (size_t i = 0; i < size; ++i) {
                out[i * 2] = digits[bytes[i] >> 4];
                out[i * 2 + 1] = digits[bytes[i] & 15];
            }
            return out;
        }

        bool Unhex(std::string_view text, std::vector<uint8_t>& out) {
            const auto digit = [](char c) {
                return c >= '0' && c <= '9'   ? c - '0'
                       : c >= 'a' && c <= 'f' ? c - 'a' + 10
                       : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                              : -1;
            };
            if (text.size() % 2)
                return false;
            out.resize(text.size() / 2);
            for (size_t i = 0; i < out.size(); ++i) {
                const int high = digit(text[i * 2]), low = digit(text[i * 2 + 1]);
                if (high < 0 || low < 0)
                    return false;
                out[i] = static_cast<uint8_t>(high << 4 | low);
            }
            return true;
        }

        // Strings of the protocol can hold anything. What is no text is written as bytes.
        bool Text(const std::string& value) {
            return !value.contains('\0') && IsValidUtf8(value);
        }

        template <class T> std::string Number(T value) {
            char text[64];
            if constexpr (std::is_floating_point_v<T>) {
                // The shortest text that reads back as the same number. Not every standard library does this.
                for (int digits = 1; digits <= std::numeric_limits<T>::max_digits10; ++digits) {
                    std::snprintf(text, sizeof(text), "%.*g", digits, static_cast<double>(value));
                    if (static_cast<T>(std::strtod(text, nullptr)) == value)
                        break;
                }
                return text;
            } else {
                const auto end = std::to_chars(text, text + sizeof(text), value).ptr;
                return {text, end};
            }
        }

        template <class T> bool ParseNumber(std::string_view text, T& value) {
            if constexpr (std::is_floating_point_v<T>) {
                const auto parsed = str::ParseDouble(text);
                if (parsed)
                    value = static_cast<T>(*parsed);
                return parsed.has_value();
            } else {
                T parsed{};
                const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
                if (error != std::errc() || end != text.data() + text.size() || text.empty())
                    return false;
                value = parsed;
                return true;
            }
        }

        std::string Join(const std::string& path, std::string_view name) {
            return path.empty() ? std::string(name) : path + "." + std::string(name);
        }

        template <class T> void List(const T& value, const std::string& path, Fields& out);

        template <class T, class Each> void Members(T& value, Each&& each) {
            auto members = glz::to_tie(value);
            constexpr size_t count = glz::reflect<std::remove_const_t<T>>::size;
            [&]<size_t... I>(std::index_sequence<I...>) {
                (each(glz::reflect<std::remove_const_t<T>>::keys[I], glz::get<I>(members)), ...);
            }(std::make_index_sequence<count>{});
        }

        template <class T> void List(const T& value, const std::string& path, Fields& out) {
            if (out.size() > kMaxFields)
                return;
            if constexpr (std::is_same_v<T, std::monostate>) {
            } else if constexpr (std::is_same_v<T, bool>) {
                out.push_back({path, "bool", value ? "true" : "false"});
            } else if constexpr (std::is_enum_v<T>) {
                out.push_back(
                    {path, NumberName<std::underlying_type_t<T>>(), Number(std::to_underlying(value))});
            } else if constexpr (std::is_arithmetic_v<T>) {
                out.push_back({path, NumberName<T>(), Number(value)});
            } else if constexpr (std::is_same_v<T, std::string>) {
                const bool text = Text(value);
                out.push_back(
                    {path, text ? "string" : "bytes", text ? value : Hex(value.data(), value.size())});
            } else if constexpr (std::is_same_v<T, net::Uuid>) {
                out.push_back({path, "uuid", Hex(value.bytes.data(), value.bytes.size())});
            } else if constexpr (std::is_same_v<T, net::Nbt>) {
                out.push_back({path, "nbt", Hex(value.bytes.data(), value.bytes.size())});
            } else if constexpr (kIsBytes<T>) {
                out.push_back({path, "bytes", Hex(value.data(), value.size())});
            } else if constexpr (kIs<T, std::optional>) {
                if (value)
                    List(*value, path, out);
                else
                    out.push_back({path, "absent", {}});
            } else if constexpr (kIs<T, std::vector>) {
                out.push_back({path, "list", Number(value.size())});
                for (size_t i = 0; i < value.size(); ++i)
                    List(static_cast<const typename T::value_type&>(value[i]), Join(path, Number(i)), out);
            } else if constexpr (kIsArray<T>) {
                for (size_t i = 0; i < value.size(); ++i)
                    List(value[i], Join(path, Number(i)), out);
            } else if constexpr (kIs<T, std::variant>) {
                out.push_back({path, "case", Number(value.index())});
                std::visit(
                    [&](const auto& held) {
                        constexpr bool again = kIs<std::remove_cvref_t<decltype(held)>, std::variant>;
                        List(held, again ? Join(path, kInner) : path, out);
                    },
                    value);
            } else {
                Members(value, [&](std::string_view name, const auto& member) {
                    List(member, Join(path, name), out);
                });
            }
        }

        // The first part of the path, which is cut off.
        std::string_view Step(std::string_view& path) {
            const size_t dot = path.find('.');
            const std::string_view step = path.substr(0, dot);
            path = dot == std::string_view::npos ? std::string_view() : path.substr(dot + 1);
            return step;
        }

        template <class T> bool Emplace(T& variant, size_t index) {
            if (variant.index() == index)
                return true;
            return [&]<size_t... I>(std::index_sequence<I...>) {
                return ((index == I && (variant.template emplace<I>(), true)) || ...);
            }(std::make_index_sequence<std::variant_size_v<T>>{});
        }

        template <class T> bool Assign(T& value, std::string_view path, const abi::PacketField& field) {
            if constexpr (std::is_same_v<T, std::monostate>) {
                return false;
            } else if constexpr (std::is_same_v<T, bool>) {
                if (!path.empty() || (field.value != "true" && field.value != "false"))
                    return false;
                value = field.value == "true";
                return true;
            } else if constexpr (std::is_enum_v<T>) {
                std::underlying_type_t<T> number{};
                if (!path.empty() || !ParseNumber(field.value, number))
                    return false;
                value = static_cast<T>(number);
                return true;
            } else if constexpr (std::is_arithmetic_v<T>) {
                return path.empty() && ParseNumber(field.value, value);
            } else if constexpr (std::is_same_v<T, std::string>) {
                if (!path.empty())
                    return false;
                if (field.type != "bytes") {
                    value = field.value;
                    return true;
                }
                std::vector<uint8_t> bytes;
                if (!Unhex(field.value, bytes))
                    return false;
                value.assign(bytes.begin(), bytes.end());
                return true;
            } else if constexpr (std::is_same_v<T, net::Uuid>) {
                std::vector<uint8_t> bytes;
                std::string text = field.value;
                std::erase(text, '-');
                if (!path.empty() || !Unhex(text, bytes) || bytes.size() != value.bytes.size())
                    return false;
                std::ranges::copy(bytes, value.bytes.begin());
                return true;
            } else if constexpr (std::is_same_v<T, net::Nbt>) {
                return path.empty() && Unhex(field.value, value.bytes);
            } else if constexpr (kIsBytes<T>) {
                std::vector<uint8_t> bytes;
                if (!path.empty() || !Unhex(field.value, bytes))
                    return false;
                value.assign(bytes.begin(), bytes.end());
                return true;
            } else if constexpr (kIs<T, std::optional>) {
                if (path.empty() && field.type == "absent") {
                    value.reset();
                    return true;
                }
                if (!value)
                    value.emplace();
                return Assign(*value, path, field);
            } else if constexpr (kIs<T, std::vector>) {
                size_t index = 0;
                if (path.empty()) {
                    if (field.type != "list" || !ParseNumber(field.value, index) || index > kMaxElements)
                        return false;
                    value.resize(index);
                    return true;
                }
                // A list only grows by one element at a time.
                if (!ParseNumber(Step(path), index) || index > value.size() || index >= kMaxElements)
                    return false;
                if (index == value.size())
                    value.emplace_back();
                return Assign(value[index], path, field);
            } else if constexpr (kIsArray<T>) {
                size_t index = 0;
                return !path.empty() && ParseNumber(Step(path), index) && index < value.size() &&
                       Assign(value[index], path, field);
            } else if constexpr (kIs<T, std::variant>) {
                if (path.empty() && field.type == "case") {
                    size_t index = 0;
                    if (!ParseNumber(field.value, index))
                        return false;
                    return Emplace(value, index);
                }
                return std::visit(
                    [&](auto& held) {
                        if constexpr (kIs<std::remove_cvref_t<decltype(held)>, std::variant>)
                            if (Step(path) != kInner)
                                return false;
                        return Assign(held, path, field);
                    },
                    value);
            } else {
                if (path.empty())
                    return false;
                const std::string_view step = Step(path);
                bool done = false;
                Members(value, [&](std::string_view name, auto& member) {
                    if (!done && name == step)
                        done = Assign(member, path, field);
                });
                return done;
            }
        }

        template <class Fn> bool With(uint32_t id, Fn&& fn) {
            return proto2259::VisitPackets([&]<class P>(std::type_identity<P>) {
                if (P::kId != id)
                    return false;
                P packet{};
                fn(packet);
                return true;
            });
        }

        template <class P> bool ReadBody(std::span<const uint8_t> body, P& packet) {
            net::ReadStream in(body.data(), body.size());
            return Read(in, packet) && in.ok;
        }

        template <class P> std::optional<std::vector<uint8_t>> WriteBody(const P& packet) {
            std::vector<uint8_t> bytes;
            net::WriteStream out(bytes);
            Write(out, packet);
            if (!out.ok)
                return std::nullopt;
            return bytes;
        }

        template <class P> bool AssignAll(P& packet, std::span<const abi::PacketField> fields) {
            return std::ranges::all_of(fields, [&](const abi::PacketField& field) {
                return Assign(packet, field.path, field);
            });
        }
    }

    bool Known(uint32_t id) {
        return With(id, [](auto&) {});
    }

    std::optional<uint32_t> IdOf(std::string_view name) {
        std::optional<uint32_t> id;
        proto2259::VisitPackets([&]<class P>(std::type_identity<P>) {
            if (name != P::kName)
                return false;
            id = P::kId;
            return true;
        });
        return id;
    }

    std::optional<Fields> Decode(uint32_t id, std::span<const uint8_t> body) {
        std::optional<Fields> out;
        With(id, [&](auto& packet) {
            if (!ReadBody(body, packet))
                return;
            Fields fields;
            List(packet, {}, fields);
            if (fields.size() <= kMaxFields)
                out = std::move(fields);
        });
        return out;
    }

    std::optional<Body> Encode(uint32_t id, std::span<const abi::PacketField> fields) {
        std::optional<Body> out;
        With(id, [&](auto& packet) {
            if (!AssignAll(packet, fields))
                return;
            if (auto bytes = WriteBody(packet))
                out = {id, std::move(*bytes)};
        });
        return out;
    }

    std::optional<std::vector<uint8_t>> Edit(uint32_t id, std::span<const uint8_t> body,
                                             std::span<const abi::PacketField> fields, bool& readable) {
        std::optional<std::vector<uint8_t>> out;
        readable = false;
        With(id, [&](auto& packet) {
            if (!ReadBody(body, packet))
                return;
            const auto same = WriteBody(packet);
            readable = same && std::ranges::equal(*same, body);
            if (readable && AssignAll(packet, fields))
                out = WriteBody(packet);
        });
        return out;
    }

    namespace {
        // Gives every value something to be seen: lists get two elements, optional values are there,
        // values of several kinds take the one that `seed` asks for.
        template <class T> void Fill(T& value, uint32_t& seed, int depth) {
            ++seed;
            if constexpr (std::is_same_v<T, std::monostate>) {
            } else if constexpr (std::is_same_v<T, bool>) {
                value = true;
            } else if constexpr (std::is_enum_v<T>) {
            } else if constexpr (std::is_floating_point_v<T>) {
                value = static_cast<T>(seed) + static_cast<T>(0.25);
            } else if constexpr (std::is_arithmetic_v<T>) {
                value = static_cast<T>(seed % 100 + 1);
            } else if constexpr (std::is_same_v<T, std::string>) {
                value = "v" + std::to_string(seed);
            } else if constexpr (std::is_same_v<T, net::Uuid>) {
                for (size_t i = 0; i < value.bytes.size(); ++i)
                    value.bytes[i] = static_cast<uint8_t>(seed + i);
            } else if constexpr (std::is_same_v<T, net::Nbt>) {
            } else if constexpr (kIsBytes<T>) {
                value = {1, 2, 3};
            } else if constexpr (kIs<T, std::optional>) {
                value.emplace();
                Fill(*value, seed, depth + 1);
            } else if constexpr (kIs<T, std::vector>) {
                if (depth > 8)
                    return;
                value.resize(2);
                for (auto& element : value)
                    Fill(element, seed, depth + 1);
            } else if constexpr (kIsArray<T>) {
                for (auto& element : value)
                    Fill(element, seed, depth + 1);
            } else if constexpr (kIs<T, std::variant>) {
                Emplace(value, seed % std::variant_size_v<T>);
                std::visit(
                    [&](auto& held) {
                        Fill(held, seed, depth + 1);
                    },
                    value);
            } else {
                Members(value, [&](std::string_view, auto& member) {
                    Fill(member, seed, depth + 1);
                });
            }
        }
    }

    RoundTrip CheckAll(bool filled) {
        RoundTrip result;
        proto2259::VisitPackets([&]<class P>(std::type_identity<P>) {
            P packet{};
            uint32_t seed = P::kId;
            if (filled)
                Fill(packet, seed, 0);
            const auto body = WriteBody(packet);
            P back{};
            // A mixture of values can make a body that the protocol itself cannot read again.
            if (!body || !ReadBody(*body, back) || WriteBody(back) != body) {
                ++result.skipped;
                result.skippedNames += std::string(P::kName) + " ";
                return false;
            }
            ++result.packets;
            const auto fields = Decode(P::kId, *body);
            const auto again = fields ? Encode(P::kId, *fields) : std::nullopt;
            bool readable = false;
            const auto edited = fields ? Edit(P::kId, *body, *fields, readable) : std::nullopt;
            if (!again || again->bytes != *body || !readable || edited != body)
                result.failures += std::string(P::kName) + "\n";
            return false;
        });
        return result;
    }
}
