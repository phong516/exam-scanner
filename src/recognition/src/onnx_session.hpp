#pragma once

// Private ONNX Runtime C API wrapper for the recognition OCR target.
//
// Only the C API (`onnxruntime_c_api.h`) is used: the C++ wrapper header
// depends on the ONNX Runtime C++ ABI, which is fragile across MinGW/MSVC
// builds. Every OrtStatus is checked; failures travel by value as `false`
// plus an English message. Nothing here throws for expected failures.

#include <onnxruntime_c_api.h>

#include <cstdint>
#include <string>
#include <vector>

namespace exam_scanner::recognition::detail {

/// Returns the ONNX Runtime API table matching the headers this build was
/// compiled against, or nullptr when the loaded runtime does not provide it.
/// Process-wide; never throws.
const OrtApi* ortApi() noexcept;

/// Returns the process-wide ONNX Runtime environment, creating it on first
/// use. Returns nullptr and fills `error` with an English diagnostic when the
/// runtime is unavailable or environment creation fails. Never throws.
OrtEnv* ortEnv(std::string& error);

/// Element type of an InputTensor/OutputTensor.
enum class TensorType {
    Float32,
    Int64,
};

/// One named input tensor passed to OnnxModel::run().
struct InputTensor {
    std::string name;
    TensorType type = TensorType::Float32;
    std::vector<int64_t> shape;
    /// Exactly product(shape) elements when type == Float32; empty otherwise.
    std::vector<float> floatData;
    /// Exactly product(shape) elements when type == Int64; empty otherwise.
    std::vector<int64_t> intData;
};

/// One named output tensor returned by OnnxModel::run(). The buffer that
/// matches `type` is filled from the OrtValue; the other stays empty.
struct OutputTensor {
    std::vector<int64_t> shape;
    TensorType type = TensorType::Float32;
    std::vector<float> floatData;
    std::vector<int64_t> intData;
};

/// Private RAII wrapper over one ONNX Runtime session (ONNX Runtime's
/// built-in CPU execution provider, C API only). Non-copyable and
/// non-movable. Never throws.
class OnnxModel {
public:
    OnnxModel() = default;
    ~OnnxModel();
    OnnxModel(const OnnxModel&) = delete;
    OnnxModel& operator=(const OnnxModel&) = delete;
    OnnxModel(OnnxModel&&) = delete;
    OnnxModel& operator=(OnnxModel&&) = delete;

    /// Loads the serialized ONNX model at `modelPath`. Returns false with
    /// `error` filled on any failure; the object stays unloaded.
    bool load(const std::string& modelPath, std::string& error);

    /// Session input/output names in the order the model declares them.
    const std::vector<std::string>& inputNames() const noexcept { return inputNames_; }
    const std::vector<std::string>& outputNames() const noexcept { return outputNames_; }

    /// Runs the session. `inputs` are matched by name (each name must be one
    /// of inputNames()); `requestedOutputs` are session output names in the
    /// desired result order. On success `outputs` has one OutputTensor per
    /// requested output; on failure it is cleared and `error` is filled.
    bool run(const std::vector<InputTensor>& inputs,
             const std::vector<std::string>& requestedOutputs,
             std::vector<OutputTensor>& outputs,
             std::string& error) const;

private:
    OrtSession* session_ = nullptr;
    std::vector<std::string> inputNames_;
    std::vector<std::string> outputNames_;
};

} // namespace exam_scanner::recognition::detail
