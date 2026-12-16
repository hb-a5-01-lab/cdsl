#pragma once

#include <gtest/gtest.h>
#include <pty.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>

namespace cdsl::test {

class TempDir {
public:
    TempDir() {
        const auto base = std::filesystem::temp_directory_path();
        for (int i = 0; i < 10000; ++i) {
            auto candidate =
                base /
                ("cdsl_audit_" + std::to_string(i) + "_" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            std::error_code ec;
            if (std::filesystem::create_directories(candidate, ec)) {
                path_ = candidate;
                return;
            }
        }
    }

    ~TempDir() {
        if (!path_.empty()) {
            std::error_code ec;
            std::filesystem::permissions(path_, std::filesystem::perms::owner_all,
                                         std::filesystem::perm_options::add, ec);
            std::filesystem::remove_all(path_, ec);
        }
    }

    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

class ScopedEnvVar {
public:
    ScopedEnvVar(const char* name, const std::string& value)
        : name_(name) {
        if (const char* old = std::getenv(name)) {
            had_old_ = true;
            old_ = old;
        }
        ::setenv(name_.c_str(), value.c_str(), 1);
    }

    ~ScopedEnvVar() {
        if (had_old_) {
            ::setenv(name_.c_str(), old_.c_str(), 1);
        } else {
            ::unsetenv(name_.c_str());
        }
    }

    ScopedEnvVar(const ScopedEnvVar&) = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    std::string name_;
    bool had_old_ = false;
    std::string old_;
};

class PtyPair {
public:
    PtyPair() = default;
    ~PtyPair() {
        close_all();
    }

    PtyPair(const PtyPair&) = delete;
    PtyPair& operator=(const PtyPair&) = delete;

    ::testing::AssertionResult open() {
        if (::openpty(&master_fd_, &slave_fd_, slave_name_, nullptr, nullptr) != 0) {
            return ::testing::AssertionFailure() << "openpty failed";
        }
        return ::testing::AssertionSuccess();
    }

    void close_master() {
        if (master_fd_ >= 0) {
            ::close(master_fd_);
            master_fd_ = -1;
        }
    }

    void close_slave() {
        if (slave_fd_ >= 0) {
            ::close(slave_fd_);
            slave_fd_ = -1;
        }
    }

    void close_all() {
        close_slave();
        close_master();
    }

    int master() const {
        return master_fd_;
    }
    int slave() const {
        return slave_fd_;
    }
    const char* slave_name() const {
        return slave_name_;
    }

private:
    int master_fd_ = -1;
    int slave_fd_ = -1;
    char slave_name_[256]{};
};

class StreamCapture {
public:
    StreamCapture() {
        ::testing::internal::CaptureStdout();
        ::testing::internal::CaptureStderr();
        active_ = true;
    }

    ~StreamCapture() {
        if (active_) {
            (void)::testing::internal::GetCapturedStdout();
            (void)::testing::internal::GetCapturedStderr();
        }
    }

    StreamCapture(const StreamCapture&) = delete;
    StreamCapture& operator=(const StreamCapture&) = delete;

    std::pair<std::string, std::string> finish() {
        active_ = false;
        return {::testing::internal::GetCapturedStdout(), ::testing::internal::GetCapturedStderr()};
    }

private:
    bool active_ = false;
};

}  // namespace cdsl::test
