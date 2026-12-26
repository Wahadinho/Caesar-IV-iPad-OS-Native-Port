#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <thread>
#include <vector>

#include <boost/filesystem.hpp>
#include "cli/extract.hpp"

extern "C" {
#include "inno.h"
#include "mspack.h"
}

namespace fs = boost::filesystem;

namespace {

static void set_err(char *err, size_t errlen, const std::string &msg) {
    if (err && errlen > 0) {
        std::snprintf(err, errlen, "%s", msg.c_str());
    }
}

static std::string to_lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static bool contains_ci(const std::string &hay, const std::string &needle) {
    return to_lower(hay).find(to_lower(needle)) != std::string::npos;
}

static bool ends_with_ci(const std::string &s, const std::string &suf) {
    if (s.size() < suf.size()) return false;
    return to_lower(s.substr(s.size() - suf.size())) == to_lower(suf);
}

static uint64_t dir_total_bytes(const fs::path &root) {
    uint64_t total = 0;
    boost::system::error_code ec;
    if (!fs::exists(root, ec)) return 0;
    for (fs::recursive_directory_iterator it(root, ec), end; it != end && !ec; it.increment(ec)) {
        boost::system::error_code fec;
        if (fs::is_regular_file(it->path(), fec)) {
            uint64_t sz = fs::file_size(it->path(), fec);
            if (!fec) total += sz;
        }
    }
    return total;
}

static bool move_merge(const fs::path &src_dir, const fs::path &dst_dir, std::string &err_out) {
    boost::system::error_code ec;
    fs::create_directories(dst_dir, ec);
    if (ec) {
        err_out = "Cannot create directory " + dst_dir.string() + ": " + ec.message();
        return false;
    }
    for (fs::directory_iterator it(src_dir, ec), end; it != end && !ec; it.increment(ec)) {
        const fs::path src = it->path();
        const fs::path dst = dst_dir / src.filename();
        boost::system::error_code tec;
        if (fs::is_directory(src, tec)) {
            if (!move_merge(src, dst, err_out)) return false;
        } else {
            if (fs::exists(dst, tec)) {
                fs::remove_all(dst, tec);
            }
            fs::rename(src, dst, tec);
            if (tec) {
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing, tec);
                if (tec) {
                    err_out = "Failed moving " + src.filename().string() + ": " + tec.message();
                    return false;
                }
                fs::remove(src, tec);
            }
        }
    }
    return true;
}

static bool extract_d3dx9_29(const fs::path &dx_exe, const fs::path &stage_dir,
                             const fs::path &dst_dll, std::string &err_out) {
    struct mscab_decompressor *d = mspack_create_cab_decompressor(nullptr);
    if (!d) {
        err_out = "mspack init failed";
        return false;
    }

    struct mscabd_cabinet *outer = d->search(d, dx_exe.c_str());
    if (!outer) {
        err_out = "CAB search failed in " + dx_exe.filename().string() +
                  " (err=" + std::to_string(d->last_error(d)) + ")";
        mspack_destroy_cab_decompressor(d);
        return false;
    }

    fs::path inner_cab = stage_dir / "_inner_d3dx9_29.cab";
    bool found_cab = false;
    int rc = MSPACK_ERR_OK;
    for (struct mscabd_cabinet *c = outer; c && !found_cab; c = c->next) {
        for (struct mscabd_file *f = c->files; f; f = f->next) {
            if (f->filename && contains_ci(f->filename, "d3dx9_29") && contains_ci(f->filename, "x86")) {
                rc = d->extract(d, f, inner_cab.c_str());
                found_cab = true;
                break;
            }
        }
    }
    d->close(d, outer);

    if (!found_cab || rc != MSPACK_ERR_OK) {
        err_out = "Failed extracting Feb2006_d3dx9_29_x86.cab (rc=" + std::to_string(rc) + ")";
        mspack_destroy_cab_decompressor(d);
        return false;
    }

    struct mscabd_cabinet *inner = d->open(d, inner_cab.c_str());
    if (!inner) {
        err_out = "Failed opening inner d3dx9_29 cab (err=" + std::to_string(d->last_error(d)) + ")";
        mspack_destroy_cab_decompressor(d);
        return false;
    }

    bool found_dll = false;
    rc = MSPACK_ERR_OK;
    for (struct mscabd_file *f = inner->files; f; f = f->next) {
        if (f->filename && to_lower(f->filename) == "d3dx9_29.dll") {
            rc = d->extract(d, f, dst_dll.c_str());
            found_dll = true;
            break;
        }
    }
    d->close(d, inner);
    mspack_destroy_cab_decompressor(d);

    boost::system::error_code ec;
    fs::remove(inner_cab, ec);

    if (!found_dll || rc != MSPACK_ERR_OK) {
        err_out = "Failed extracting d3dx9_29.dll from inner cab (rc=" + std::to_string(rc) + ")";
        return false;
    }
    return true;
}

} // namespace

extern "C" bool inno_unpack(const char *setup, const char *dest, InnoProgress progress,
                            char *err, size_t errlen) {
    if (!setup || !dest) {
        set_err(err, errlen, "Invalid setup or destination path");
        return false;
    }

    fs::path setup_path(setup);
    fs::path dest_path(dest);
    fs::path stage_dir = dest_path / "_inno_stage";

    boost::system::error_code ec;
    if (fs::is_directory(dest_path, ec)) {
        std::vector<fs::path> stale;
        for (fs::directory_iterator it(dest_path, ec), end; it != end && !ec; it.increment(ec)) {
            std::string n = it->path().filename().string();
            if (n.rfind("{app}", 0) == 0 || n.rfind("{tmp}", 0) == 0) {
                stale.push_back(it->path());
            }
        }
        for (const auto &sp : stale) {
            boost::system::error_code rec;
            fs::remove_all(sp, rec);
        }
    }
    fs::remove_all(stage_dir, ec);
    fs::create_directories(stage_dir, ec);
    if (ec) {
        set_err(err, errlen, "Cannot create staging dir: " + ec.message());
        return false;
    }

    uint64_t setup_size = fs::file_size(setup_path, ec);
    if (ec || setup_size == 0) setup_size = 1024ULL * 1024ULL * 1024ULL;
    uint64_t est_total = (uint64_t)(setup_size * 1.45);

    std::atomic<bool> stop_prog{false};
    std::thread prog_thread;
    if (progress) {
        progress(0, est_total);
        prog_thread = std::thread([&]() {
            while (!stop_prog.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                if (stop_prog.load()) break;
                uint64_t done = dir_total_bytes(stage_dir);
                uint64_t tot = (done >= est_total) ? (done + 16ULL * 1024ULL * 1024ULL) : est_total;
                progress(done, tot);
            }
        });
    }

    auto join_prog = [&]() {
        stop_prog.store(true);
        if (prog_thread.joinable()) prog_thread.join();
    };

    try {
        extract_options o;
        o.quiet = true;
        o.silent = true;
        o.extract = true;
        o.extract_temp = true;
        o.extract_unknown = true;
        o.preserve_file_times = false;
        o.gog = false;
        o.gog_galaxy = false;
        o.codepage = 0;
        o.filenames.set_expand(true);
        o.filenames.set_lowercase(false);
        o.collisions = OverwriteCollisions;
        o.output_dir = stage_dir;

        process_file(setup_path, o);
    } catch (const std::exception &e) {
        join_prog();
        fs::remove_all(stage_dir, ec);
        set_err(err, errlen, std::string("innoextract failed: ") + e.what());
        return false;
    } catch (...) {
        join_prog();
        fs::remove_all(stage_dir, ec);
        set_err(err, errlen, "innoextract failed with unknown error");
        return false;
    }

    join_prog();

    std::string move_err;
    fs::path app_dir = stage_dir / "app";
    if (fs::is_directory(app_dir, ec)) {
        if (!move_merge(app_dir, dest_path, move_err)) {
            fs::remove_all(stage_dir, ec);
            set_err(err, errlen, move_err);
            return false;
        }
    } else {
        for (fs::directory_iterator it(stage_dir, ec), end; it != end && !ec; it.increment(ec)) {
            if (to_lower(it->path().filename().string()) == "tmp") continue;
            fs::path dst = dest_path / it->path().filename();
            if (fs::is_directory(it->path(), ec)) {
                if (!move_merge(it->path(), dst, move_err)) {
                    fs::remove_all(stage_dir, ec);
                    set_err(err, errlen, move_err);
                    return false;
                }
            } else {
                fs::remove_all(dst, ec);
                fs::rename(it->path(), dst, ec);
            }
        }
    }

    // Izvuci d3dx9_29.dll iz DirectX redistributable paketa u tmp/ ako već ne postoji
    fs::path target_dll = dest_path / "d3dx9_29.dll";
    if (!fs::exists(target_dll, ec)) {
        fs::path dx_exe;
        fs::path tmp_dir = stage_dir / "tmp";
        if (fs::is_directory(tmp_dir, ec)) {
            for (fs::recursive_directory_iterator it(tmp_dir, ec), end; it != end && !ec; it.increment(ec)) {
                std::string name = it->path().filename().string();
                if (contains_ci(name, "directx") && ends_with_ci(name, ".exe")) {
                    dx_exe = it->path();
                    break;
                }
            }
        }
        if (!dx_exe.empty()) {
            std::string dx_err;
            if (!extract_d3dx9_29(dx_exe, stage_dir, target_dll, dx_err)) {
                fs::remove_all(stage_dir, ec);
                set_err(err, errlen, dx_err);
                return false;
            }
        }
    }

    fs::remove_all(stage_dir, ec);
    if (progress) progress(est_total, est_total);
    return true;
}
