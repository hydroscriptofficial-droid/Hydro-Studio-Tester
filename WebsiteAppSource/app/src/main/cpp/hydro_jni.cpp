#include <jni.h>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <system_error>

#define main hydro_cli_main
#include "../../../../../runtime/language/src/main.cpp"
#undef main

namespace {
std::mutex hydro_run_mutex;
constexpr const char* ERROR_MARKER = "\x1eHYDRO_ERROR\x1e";

std::string fromJava(JNIEnv* env, jstring value) {
    if (!value) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (!chars) return {};
    std::string result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result;
}
}

extern "C"
JNIEXPORT jstring JNICALL
Java_com_hydro_website_NativeHydroRuntime_runSource(
    JNIEnv* env,
    jclass,
    jstring javaSource,
    jstring javaWorkDir
) {
    std::lock_guard<std::mutex> lock(hydro_run_mutex);
    const std::string source = fromJava(env, javaSource);
    const std::string workDir = fromJava(env, javaWorkDir);

    std::ostringstream capturedOut;
    std::ostringstream capturedErr;
    std::string error;
    auto* oldOut = std::cout.rdbuf(capturedOut.rdbuf());
    auto* oldErr = std::cerr.rdbuf(capturedErr.rdbuf());

    std::filesystem::path previousDir;
    bool changedDir = false;

    try {
        previousDir = std::filesystem::current_path();
        if (!workDir.empty()) {
            std::filesystem::current_path(workDir);
            changedDir = true;
        }

        hydro::Interpreter interpreter;
        hydro::executeSource(interpreter, source);
    } catch (const hydro::ReturnSignal&) {
        error = "return used outside a function";
    } catch (const std::exception& e) {
        error = e.what();
    } catch (...) {
        error = "Unknown native Runtime error";
    }

    std::cout.flush();
    std::cerr.flush();
    std::cout.rdbuf(oldOut);
    std::cerr.rdbuf(oldErr);

    if (changedDir) {
        std::error_code ec;
        std::filesystem::current_path(previousDir, ec);
        if (ec && error.empty()) error = "Could not restore app working directory: " + ec.message();
    }

    std::string output = capturedOut.str();
    const std::string stderrText = capturedErr.str();
    if (!stderrText.empty()) {
        if (!output.empty() && output.back() != '\n') output += '\n';
        output += stderrText;
    }
    if (!error.empty()) {
        if (!output.empty() && output.back() != '\n') output += '\n';
        output += ERROR_MARKER;
        output += error;
    }

    return env->NewStringUTF(output.c_str());
}
