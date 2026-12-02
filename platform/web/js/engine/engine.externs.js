var Godot;
var WebAssembly = {};
WebAssembly.instantiate = function(buffer, imports) {};
WebAssembly.instantiateStreaming = function(response, imports) {};

// WebGPU (navigator.gpu, GPUAdapter, GPUDevice and the rest) comes from Closure's own
// w3c_webgpu.js externs, bundled since the Closure that ships with Emscripten 6.0.12.
// Declaring them here again is a JSC_VAR_MULTIPLY_DECLARED_ERROR under CI's werror.
