#pragma once
#ifndef SSEPARSER_HPP
#define SSEPARSER_HPP

#include "Response.hpp"
#include <cctype>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

struct SseEvent {
    std::string id;
    std::string event;
    std::string data;
    std::optional<long> retryMs;
};

class SseParser {
  public:
    static constexpr std::size_t defaultMaxBufferBytes = 16 * 1024 * 1024;

    using EventCallback = std::function<StreamControl(const SseEvent &)>;

    template <class Fn>
        requires std::invocable<Fn &, const SseEvent &>
    explicit SseParser(Fn cb,
                       std::size_t maxBufferBytes = defaultMaxBufferBytes)
        : maxBufferBytes_(maxBufferBytes) {
        using Ret = std::invoke_result_t<Fn &, const SseEvent &>;
        if constexpr (std::is_same_v<Ret, StreamControl>) {
            callback_ = std::move(cb);
        } else {
            static_assert(
                std::is_void_v<Ret>,
                "SseParser callback must return void or StreamControl");
            callback_ = [f = std::move(cb)](const SseEvent &ev) mutable {
                f(ev);
                return StreamControl::Continue;
            };
        }
    }

    StreamControl feed(std::string_view chunk) {
        if (stopped_) {
            return StreamControl::Stop;
        }
        if (chunk.empty()) {
            return StreamControl::Continue;
        }

        if (!bomChecked_) {
            chunk = consumeBom(chunk);
            if (chunk.empty()) {
                return StreamControl::Continue;
            }
        }

        std::size_t i = 0;
        if (pendingCr_) {
            pendingCr_ = false;
            if (chunk[0] == '\n') {
                i = 1;
            }
        }

        while (i < chunk.size()) {
            const std::size_t pos = chunk.find_first_of("\r\n", i);
            if (pos == std::string_view::npos) {
                appendToLineBuffer(chunk.substr(i));
                break;
            }

            appendToLineBuffer(chunk.substr(i, pos - i));
            const StreamControl ctrl = processLine(lineBuffer_);
            lineBuffer_.clear();
            if (ctrl == StreamControl::Stop) {
                stopped_ = true;
                return StreamControl::Stop;
            }

            if (chunk[pos] == '\r') {
                if (pos + 1 < chunk.size() && chunk[pos + 1] == '\n') {
                    i = pos + 2;
                } else if (pos + 1 == chunk.size()) {
                    pendingCr_ = true;
                    i = pos + 1;
                } else {
                    i = pos + 1;
                }
            } else {
                i = pos + 1;
            }
        }

        return StreamControl::Continue;
    }

    void reset() {
        lineBuffer_.clear();
        current_ = SseEvent{};
        lastEventId_.clear();
        retryMs_.reset();
        bomPrefix_.clear();
        bomChecked_ = false;
        pendingCr_ = false;
        hasData_ = false;
        stopped_ = false;
    }

    const std::string &lastEventId() const noexcept { return lastEventId_; }
    std::optional<long> retryMs() const noexcept { return retryMs_; }

  private:
    std::string_view consumeBom(std::string_view chunk) {
        static constexpr std::string_view bom = "\xEF\xBB\xBF";
        while (!chunk.empty() && bomPrefix_.size() < 3) {
            if (chunk[0] != bom[bomPrefix_.size()]) {
                if (!bomPrefix_.empty()) {
                    appendToLineBuffer(bomPrefix_);
                    bomPrefix_.clear();
                }
                bomChecked_ = true;
                return chunk;
            }
            bomPrefix_.push_back(chunk[0]);
            chunk.remove_prefix(1);
        }
        if (bomPrefix_.size() == 3) {
            bomPrefix_.clear();
            bomChecked_ = true;
        }
        return chunk;
    }

    std::size_t currentBufferedBytes() const noexcept {
        return lineBuffer_.size() + current_.data.size() +
               current_.event.size() + lastEventId_.size();
    }

    void appendToLineBuffer(std::string_view piece) {
        if (currentBufferedBytes() + piece.size() > maxBufferBytes_) {
            throw std::runtime_error("SSE buffer limit exceeded");
        }
        lineBuffer_.append(piece);
    }

    StreamControl processLine(std::string_view line) {
        if (line.empty()) {
            return dispatchEvent();
        }
        if (line[0] == ':') {
            return StreamControl::Continue;
        }

        const std::size_t colon = line.find(':');
        std::string_view field;
        std::string_view value;
        if (colon == std::string_view::npos) {
            field = line;
        } else {
            field = line.substr(0, colon);
            value = line.substr(colon + 1);
            if (!value.empty() && value[0] == ' ') {
                value.remove_prefix(1);
            }
        }

        if (field == "event") {
            if (currentBufferedBytes() - current_.event.size() + value.size() >
                maxBufferBytes_) {
                throw std::runtime_error("SSE buffer limit exceeded");
            }
            current_.event.assign(value);
        } else if (field == "data") {
            if (currentBufferedBytes() + value.size() + 1 > maxBufferBytes_) {
                throw std::runtime_error("SSE buffer limit exceeded");
            }
            if (hasData_) {
                current_.data.push_back('\n');
            }
            current_.data.append(value);
            hasData_ = true;
        } else if (field == "id") {
            if (value.find('\0') == std::string_view::npos) {
                if (currentBufferedBytes() - lastEventId_.size() +
                        value.size() >
                    maxBufferBytes_) {
                    throw std::runtime_error("SSE buffer limit exceeded");
                }
                lastEventId_.assign(value);
                current_.id = lastEventId_;
            }
        } else if (field == "retry") {
            if (!value.empty() &&
                std::all_of(value.begin(), value.end(), [](unsigned char c) {
                    return std::isdigit(c) != 0;
                })) {
                long parsed = 0;
                const auto [ptr, ec] = std::from_chars(
                    value.data(), value.data() + value.size(), parsed);
                if (ec == std::errc{} && ptr == value.data() + value.size()) {
                    retryMs_ = parsed;
                    current_.retryMs = parsed;
                }
            }
        }

        return StreamControl::Continue;
    }

    StreamControl dispatchEvent() {
        if (!hasData_) {
            current_.event.clear();
            current_.retryMs.reset();
            return StreamControl::Continue;
        }

        current_.id = lastEventId_;
        if (current_.event.empty()) {
            current_.event = "message";
        }
        SseEvent toEmit = std::move(current_);
        current_ = SseEvent{};
        hasData_ = false;

        if (callback_) {
            return callback_(toEmit);
        }
        return StreamControl::Continue;
    }

    EventCallback callback_;
    std::size_t maxBufferBytes_;
    std::string lineBuffer_;
    SseEvent current_;
    std::string lastEventId_;
    std::optional<long> retryMs_;
    std::string bomPrefix_;
    bool bomChecked_{false};
    bool pendingCr_{false};
    bool hasData_{false};
    bool stopped_{false};
};

#endif // SSEPARSER_HPP
