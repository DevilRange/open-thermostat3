#pragma once

#include <cstddef>
#include <string_view>

#include "ot3/update/reception.h"
#include "ot3/update/request_rules.h"

namespace ot3::update {

/// A request that the task `OTA` answers. It has to live until accept() or finish() was called, once.
class Request {
public:
    Request() = default;
    Request(const Request&) = delete;
    Request& operator=(const Request&) = delete;
    Request(Request&&) = delete;
    Request& operator=(Request&&) = delete;

    /// It is being done. version: the one that will run.
    virtual void accept(std::string_view version) = 0;
    /// Nothing was changed. The texts live until the function returns. The connection may be gone.
    virtual void refuse(const Refusal& refusal) = 0;
    /// After refuse(), as soon as the lock is free again: gives the connection back. The browser sends the rest of a
    /// file all the same, so that can last several seconds. The object may already bring the next request meanwhile.
    virtual void finish() = 0;
    /// The settings that the vendor's version does not know are to go before it starts. Ignored for one of ours.
    [[nodiscard]] virtual bool removes_extras() const = 0;

protected:
    ~Request() = default;
};

/// A request that brings a firmware file. After accept() the browser is not needed any more.
class Upload : public Request, public Connection {
public:
    Upload() = default;
    Upload(const Upload&) = delete;
    Upload& operator=(const Upload&) = delete;
    Upload(Upload&&) = delete;
    Upload& operator=(Upload&&) = delete;

    /// What the request says about its length.
    [[nodiscard]] virtual std::size_t file_bytes() const = 0;

protected:
    ~Upload() = default;
};

}  // namespace ot3::update
