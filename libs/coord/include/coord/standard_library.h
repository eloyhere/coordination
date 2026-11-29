#pragma once

#include <string>

namespace coord {

/// Read the ordinary Coo source of the standard annotation library. The source
/// lives in `lib/standard/annotations.coo`; `COORD_STDLIB_DIR` (environment or
/// build-time define) selects the directory. Returns an empty string and fills
/// `error` when the file cannot be read.
[[nodiscard]] std::string standardAnnotationsSource(
    std::string* error = nullptr);

/// Read the ordinary Coo source of the standard utility library
/// (`lib/standard/utility.coo`): the stable utility entry point. Callable
/// interfaces live in `lambda.coo`.
[[nodiscard]] std::string standardUtilitySource(std::string* error = nullptr);

/// Read the ordinary Coo source of the standard callable-interface library
/// (`lib/standard/lambda.coo`): Function, Consumer, Predicate, Supplier,
/// BiFunction, Action and ElseAction, all declared with abstract `operator()`.
[[nodiscard]] std::string standardLambdaSource(std::string* error = nullptr);

/// Read the ordinary Coo source of the standard pseudo-random library
/// (`lib/standard/random.coo`): Random, SplitMix64, Xoshiro256, UniformInt and
/// UniformFloat. Declarations are skipped by the driver when the user module
/// already declares one of those names.
[[nodiscard]] std::string standardRandomSource(std::string* error = nullptr);

/// Read the ordinary Coo source of the standard duration library
/// (`lib/standard/time.coo`): `Duration`, a signed 64-bit nanosecond count with
/// checked conversions and arithmetic. Declarations are skipped by the driver
/// when the user module already declares `Duration`.
[[nodiscard]] std::string standardTimeSource(std::string* error = nullptr);

/// Read the ordinary Coo source of the standard mathematics library
/// (`lib/standard/mathematics.coo`): `Vector2`/`Vector3`/`Vector4` with
/// add/sub/scale/dot/length/normalized, plus `Sqrt` and `Pow`. The whole module
/// is skipped by the driver when the user module already declares any of its
/// top-level names. `Matrix`, `Sin` and `Cos` are deliberately not provided.
[[nodiscard]] std::string standardMathematicsSource(
    std::string* error = nullptr);

/// Read the ordinary Coo source of the standard string helper library
/// (`lib/standard/string.coo`): `StringBuilder` with append/appendLine/clear/
/// partCount/toString. The module is skipped entirely if the user already
/// declares `StringBuilder`.
[[nodiscard]] std::string standardStringSource(std::string* error = nullptr);

/// Read the ordinary Coo source of the minimal standard IO library
/// (`lib/standard/io.coo`): Reader/Writer plus in-memory StringReader and
/// StringWriter. File/Stream/Span/Console are future work. Skipped entirely
/// when the user declares one of its top-level names.
[[nodiscard]] std::string standardIoSource(std::string* error = nullptr);

/// Read the ordinary Coo source of the standard collection helper library
/// (`lib/standard/collection.coo`): generic `any`, `all`, `count`, `filter` and
/// `map` over `Array<T>` with a function-typed predicate/transform. The whole
/// module is skipped by the driver when the user module already declares any of
/// those top-level names.
[[nodiscard]] std::string standardCollectionSource(std::string* error = nullptr);

/// Read the ordinary Coo source of the standard file wrapper library
/// (`lib/standard/file.coo`): `File`, a thin wrapper over the compiler-prelude
/// `readFile`/`writeFile`/`fileExists`/`deleteFile` builtins. The whole module
/// is skipped by the driver when the user module already declares a top-level
/// `File`.
[[nodiscard]] std::string standardFileSource(std::string* error = nullptr);

}  // namespace coord
