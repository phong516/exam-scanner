#include "onnx_session.hpp"

#include <cstddef>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace exam_scanner::recognition::detail {
namespace {

/// Releases an OrtStatus, appending its message to `error` under `context`.
/// Returns true when `status` was null (success).
bool checkStatus(const OrtApi* api, OrtStatus* status, std::string& error, std::string_view context)
{
    if (status == nullptr) {
        return true;
    }
    error.assign(context.data(), context.size());
    const char* message = api->GetErrorMessage(status);
    if (message != nullptr) {
        error += ": ";
        error += message;
    }
    api->ReleaseStatus(status);
    return false;
}

std::string apiUnavailableMessage()
{
    return "ONNX Runtime API version " + std::to_string(ORT_API_VERSION)
           + " is not available in the loaded runtime library";
}

struct SessionDeleter {
    void operator()(OrtSession* session) const noexcept
    {
        const OrtApi* api = ortApi();
        if (session != nullptr && api != nullptr) {
            api->ReleaseSession(session);
        }
    }
};
using SessionPtr = std::unique_ptr<OrtSession, SessionDeleter>;

struct SessionOptionsDeleter {
    void operator()(OrtSessionOptions* options) const noexcept
    {
        const OrtApi* api = ortApi();
        if (options != nullptr && api != nullptr) {
            api->ReleaseSessionOptions(options);
        }
    }
};
using SessionOptionsPtr = std::unique_ptr<OrtSessionOptions, SessionOptionsDeleter>;

struct MemoryInfoDeleter {
    void operator()(OrtMemoryInfo* info) const noexcept
    {
        const OrtApi* api = ortApi();
        if (info != nullptr && api != nullptr) {
            api->ReleaseMemoryInfo(info);
        }
    }
};
using MemoryInfoPtr = std::unique_ptr<OrtMemoryInfo, MemoryInfoDeleter>;

struct TensorInfoDeleter {
    void operator()(OrtTensorTypeAndShapeInfo* info) const noexcept
    {
        const OrtApi* api = ortApi();
        if (info != nullptr && api != nullptr) {
            api->ReleaseTensorTypeAndShapeInfo(info);
        }
    }
};
using TensorInfoPtr = std::unique_ptr<OrtTensorTypeAndShapeInfo, TensorInfoDeleter>;

struct EnvDeleter {
    void operator()(OrtEnv* env) const noexcept
    {
        const OrtApi* api = ortApi();
        if (env != nullptr && api != nullptr) {
            api->ReleaseEnv(env);
        }
    }
};

struct EnvState {
    std::unique_ptr<OrtEnv, EnvDeleter> env;
    std::string error;
};

/// Creates the process-wide OrtEnv on first use. The function-local static
/// is initialized once (thread-safe) and released at process exit, after
/// sessions created from it are gone.
EnvState& envState()
{
    static EnvState state = []() {
        EnvState result;
        const OrtApi* api = ortApi();
        if (api == nullptr) {
            result.error = apiUnavailableMessage();
            return result;
        }
        OrtEnv* env = nullptr;
        OrtStatus* status = api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "exam_scanner", &env);
        if (status != nullptr) {
            result.error = "failed to create ONNX Runtime environment";
            const char* message = api->GetErrorMessage(status);
            if (message != nullptr) {
                result.error += ": ";
                result.error += message;
            }
            api->ReleaseStatus(status);
            return result;
        }
        result.env.reset(env);
        return result;
    }();
    return state;
}

/// Releases a model input/output name allocated by the ONNX Runtime
/// allocator. Any (unexpected) status from AllocatorFree is released.
void freeName(const OrtApi* api, OrtAllocator* allocator, char* name) noexcept
{
    if (name == nullptr) {
        return;
    }
    OrtStatus* status = api->AllocatorFree(allocator, name);
    if (status != nullptr) {
        api->ReleaseStatus(status);
    }
}

bool collectNames(const OrtApi* api, const OrtSession* session, bool wantInputs,
                  std::vector<std::string>& names, std::string& error)
{
    const std::string_view noun = wantInputs ? "input" : "output";

    std::size_t count = 0;
    OrtStatus* status = wantInputs ? api->SessionGetInputCount(session, &count)
                                   : api->SessionGetOutputCount(session, &count);
    if (!checkStatus(api, status, error,
                     std::string("failed to query model ") + std::string(noun) + " count")) {
        return false;
    }

    OrtAllocator* allocator = nullptr;
    if (!checkStatus(api, api->GetAllocatorWithDefaultOptions(&allocator), error,
                     "failed to get the ONNX Runtime default allocator")) {
        return false;
    }

    names.clear();
    names.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        char* name = nullptr;
        status = wantInputs ? api->SessionGetInputName(session, index, allocator, &name)
                            : api->SessionGetOutputName(session, index, allocator, &name);
        if (!checkStatus(api, status, error,
                         std::string("failed to query model ") + std::string(noun) + " name")) {
            freeName(api, allocator, name);
            return false;
        }
        if (name == nullptr) {
            error = "ONNX Runtime returned no name for a model " + std::string(noun);
            return false;
        }
        names.emplace_back(name);
        if (!checkStatus(api, api->AllocatorFree(allocator, name), error,
                         "failed to free a model name")) {
            return false;
        }
    }
    return true;
}

bool readModelFile(const std::string& path, std::vector<char>& bytes, std::string& error)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        error = "cannot open model file: " + path;
        return false;
    }
    const std::streamoff end = file.tellg();
    if (end <= 0) {
        error = "model file is empty or unreadable: " + path;
        return false;
    }
    file.seekg(0, std::ios::beg);
    if (!file) {
        error = "cannot seek in model file: " + path;
        return false;
    }
    bytes.resize(static_cast<std::size_t>(end));
    if (!file.read(bytes.data(), static_cast<std::streamsize>(end))) {
        error = "failed to read model file: " + path;
        return false;
    }
    return true;
}

std::size_t elementCountOf(const std::vector<int64_t>& shape)
{
    if (shape.empty()) {
        return 0;
    }
    std::size_t count = 1;
    for (int64_t dim : shape) {
        if (dim <= 0) {
            return 0;
        }
        const std::size_t size = static_cast<std::size_t>(dim);
        if (count > std::numeric_limits<std::size_t>::max() / size) {
            return 0;
        }
        count *= size;
    }
    return count;
}

/// Owns a list of OrtValue* created by the runtime; releases all of them on
/// scope exit.
class ValueList {
public:
    ValueList(const OrtApi* api, std::size_t count) : api_(api), values_(count, nullptr) {}
    ValueList(const ValueList&) = delete;
    ValueList& operator=(const ValueList&) = delete;
    ~ValueList()
    {
        if (api_ == nullptr) {
            return;
        }
        for (OrtValue* value : values_) {
            if (value != nullptr) {
                api_->ReleaseValue(value);
            }
        }
    }

    OrtValue** data() noexcept { return values_.data(); }
    OrtValue*& operator[](std::size_t index) noexcept { return values_[index]; }

private:
    const OrtApi* api_ = nullptr;
    std::vector<OrtValue*> values_;
};

} // namespace

const OrtApi* ortApi() noexcept
{
    static const OrtApi* const api = []() noexcept -> const OrtApi* {
        const OrtApiBase* base = OrtGetApiBase();
        if (base == nullptr || base->GetApi == nullptr) {
            return nullptr;
        }
        return base->GetApi(ORT_API_VERSION);
    }();
    return api;
}

OrtEnv* ortEnv(std::string& error)
{
    EnvState& state = envState();
    if (!state.env) {
        error = state.error;
        return nullptr;
    }
    return state.env.get();
}

OnnxModel::~OnnxModel()
{
    if (session_ != nullptr) {
        const OrtApi* api = ortApi();
        if (api != nullptr) {
            api->ReleaseSession(session_);
        }
        session_ = nullptr;
    }
}

bool OnnxModel::load(const std::string& modelPath, std::string& error)
{
    if (session_ != nullptr) {
        error = "the model is already loaded";
        return false;
    }
    const OrtApi* api = ortApi();
    if (api == nullptr) {
        error = apiUnavailableMessage();
        return false;
    }
    OrtEnv* env = ortEnv(error);
    if (env == nullptr) {
        return false;
    }

    std::vector<char> modelBytes;
    if (!readModelFile(modelPath, modelBytes, error)) {
        return false;
    }

    OrtSessionOptions* rawOptions = nullptr;
    if (!checkStatus(api, api->CreateSessionOptions(&rawOptions), error,
                     "failed to create ONNX Runtime session options")) {
        return false;
    }
    SessionOptionsPtr options(rawOptions);
    if (!checkStatus(api,
                     api->SetSessionGraphOptimizationLevel(options.get(), ORT_ENABLE_ALL), error,
                     "failed to configure ONNX Runtime graph optimization")) {
        return false;
    }

    // No execution provider is appended: ONNX Runtime's built-in CPU
    // execution provider is used by default.
    const std::string context = "failed to load ONNX model " + modelPath;
    OrtSession* rawSession = nullptr;
    if (!checkStatus(api,
                     api->CreateSessionFromArray(env, modelBytes.data(), modelBytes.size(),
                                                 options.get(), &rawSession),
                     error, context)) {
        return false;
    }
    SessionPtr session(rawSession);

    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
    if (!collectNames(api, session.get(), true, inputs, error)
        || !collectNames(api, session.get(), false, outputs, error)) {
        return false;
    }

    session_ = session.release();
    inputNames_ = std::move(inputs);
    outputNames_ = std::move(outputs);
    return true;
}

bool OnnxModel::run(const std::vector<InputTensor>& inputs,
                    const std::vector<std::string>& requestedOutputs,
                    std::vector<OutputTensor>& outputs,
                    std::string& error) const
{
    outputs.clear();
    if (session_ == nullptr) {
        error = "the model is not loaded";
        return false;
    }
    const OrtApi* api = ortApi();
    if (api == nullptr) {
        error = apiUnavailableMessage();
        return false;
    }

    // Reject unknown names up front so the caller gets a clear message
    // instead of an opaque runtime failure.
    for (const InputTensor& input : inputs) {
        bool known = false;
        for (const std::string& name : inputNames_) {
            if (name == input.name) {
                known = true;
                break;
            }
        }
        if (!known) {
            error = "unknown model input name: " + input.name;
            return false;
        }
    }
    for (const std::string& requested : requestedOutputs) {
        bool known = false;
        for (const std::string& name : outputNames_) {
            if (name == requested) {
                known = true;
                break;
            }
        }
        if (!known) {
            error = "unknown model output name: " + requested;
            return false;
        }
    }

    OrtMemoryInfo* rawMemoryInfo = nullptr;
    if (!checkStatus(api,
                     api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &rawMemoryInfo),
                     error, "failed to create ONNX Runtime CPU memory info")) {
        return false;
    }
    MemoryInfoPtr memoryInfo(rawMemoryInfo);

    ValueList inputValues(api, inputs.size());
    std::vector<const char*> inputNamePtrs;
    inputNamePtrs.reserve(inputs.size());
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const InputTensor& input = inputs[i];
        const std::size_t elementCount = elementCountOf(input.shape);
        if (elementCount == 0) {
            error = "input tensor '" + input.name + "' has an empty or invalid shape";
            return false;
        }

        const void* constData = nullptr;
        std::size_t byteCount = 0;
        ONNXTensorElementDataType elementType = ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
        if (input.type == TensorType::Float32) {
            if (input.floatData.size() != elementCount) {
                error = "input tensor '" + input.name + "' data does not match its shape";
                return false;
            }
            constData = input.floatData.data();
            byteCount = elementCount * sizeof(float);
            elementType = ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
        } else {
            if (input.intData.size() != elementCount) {
                error = "input tensor '" + input.name + "' data does not match its shape";
                return false;
            }
            constData = input.intData.data();
            byteCount = elementCount * sizeof(int64_t);
            elementType = ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64;
        }

        // CreateTensorWithDataAsOrtValue takes void* although the runtime
        // only reads input tensors (as documented in the C API header). The
        // backing vectors outlive the Run() call below.
        void* data = const_cast<void*>(constData);
        OrtValue* value = nullptr;
        if (!checkStatus(api,
                         api->CreateTensorWithDataAsOrtValue(memoryInfo.get(), data, byteCount,
                                                             input.shape.data(),
                                                             input.shape.size(), elementType,
                                                             &value),
                         error, "failed to create input tensor '" + input.name + "'")) {
            return false;
        }
        inputValues[i] = value;
        inputNamePtrs.push_back(input.name.c_str());
    }

    ValueList outputValues(api, requestedOutputs.size());
    std::vector<const char*> outputNamePtrs;
    outputNamePtrs.reserve(requestedOutputs.size());
    for (const std::string& requested : requestedOutputs) {
        outputNamePtrs.push_back(requested.c_str());
    }

    if (!checkStatus(api,
                     api->Run(session_, nullptr, inputNamePtrs.data(), inputValues.data(),
                              inputNamePtrs.size(), outputNamePtrs.data(), outputNamePtrs.size(),
                              outputValues.data()),
                     error, "ONNX Runtime session run failed")) {
        return false;
    }

    std::vector<OutputTensor> collected;
    collected.reserve(requestedOutputs.size());
    for (std::size_t i = 0; i < requestedOutputs.size(); ++i) {
        const std::string& outputName = requestedOutputs[i];
        OrtValue* value = outputValues[i];
        if (value == nullptr) {
            error = "ONNX Runtime returned no value for output '" + outputName + "'";
            return false;
        }

        OrtTensorTypeAndShapeInfo* rawInfo = nullptr;
        if (!checkStatus(api, api->GetTensorTypeAndShape(value, &rawInfo), error,
                         "failed to inspect output tensor '" + outputName + "'")) {
            return false;
        }
        TensorInfoPtr info(rawInfo);

        ONNXTensorElementDataType elementType = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
        if (!checkStatus(api, api->GetTensorElementType(info.get(), &elementType), error,
                         "failed to read the element type of output '" + outputName + "'")) {
            return false;
        }

        std::size_t dimensionCount = 0;
        if (!checkStatus(api, api->GetDimensionsCount(info.get(), &dimensionCount), error,
                         "failed to read the rank of output '" + outputName + "'")) {
            return false;
        }
        std::vector<int64_t> shape(dimensionCount, 0);
        if (dimensionCount > 0
            && !checkStatus(api, api->GetDimensions(info.get(), shape.data(), dimensionCount),
                            error, "failed to read the shape of output '" + outputName + "'")) {
            return false;
        }
        for (int64_t dim : shape) {
            if (dim < 0) {
                error = "output '" + outputName + "' has a dynamic dimension at run time";
                return false;
            }
        }

        std::size_t elementCount = 0;
        if (!checkStatus(api, api->GetTensorShapeElementCount(info.get(), &elementCount), error,
                         "failed to read the element count of output '" + outputName + "'")) {
            return false;
        }

        void* rawData = nullptr;
        if (!checkStatus(api, api->GetTensorMutableData(value, &rawData), error,
                         "failed to read the data of output '" + outputName + "'")) {
            return false;
        }

        OutputTensor output;
        output.shape = std::move(shape);
        if (elementType == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
            output.type = TensorType::Float32;
            if (elementCount > 0) {
                if (rawData == nullptr) {
                    error = "output '" + outputName + "' has no data buffer";
                    return false;
                }
                output.floatData.resize(elementCount);
                std::memcpy(output.floatData.data(), rawData, elementCount * sizeof(float));
            }
        } else if (elementType == ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64) {
            output.type = TensorType::Int64;
            if (elementCount > 0) {
                if (rawData == nullptr) {
                    error = "output '" + outputName + "' has no data buffer";
                    return false;
                }
                output.intData.resize(elementCount);
                std::memcpy(output.intData.data(), rawData, elementCount * sizeof(int64_t));
            }
        } else {
            error = "output '" + outputName + "' has an unsupported element type";
            return false;
        }
        collected.push_back(std::move(output));
    }

    outputs = std::move(collected);
    return true;
}

} // namespace exam_scanner::recognition::detail
