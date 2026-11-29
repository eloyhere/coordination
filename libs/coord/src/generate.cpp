#include "coord/codegen.h"

#include "coord/native.h"
#include "coord/sema.h"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <sstream>

namespace coord {
namespace {

std::string pascalCase(std::string name) {
  if (!name.empty()) {
    name[0] = static_cast<char>(
        std::toupper(static_cast<unsigned char>(name[0])));
  }
  return name;
}

const FieldInfo* findFieldInfo(const Type* type, std::string_view name) {
  if (type == nullptr) {
    return nullptr;
  }
  for (const FieldInfo& field : type->fields) {
    if (field.name == name) {
      return &field;
    }
  }
  return findFieldInfo(type->base, name);
}

bool typeHasAccessibleMember(const Type* type, std::string_view name) {
  if (type == nullptr) {
    return false;
  }
  for (const FieldInfo& field : type->fields) {
    if (field.name == name &&
        (field.access == Access::Public || field.access == Access::Default)) {
      return true;
    }
  }
  for (const MethodInfo& method : type->methods) {
    if (method.name == name &&
        (method.access == Access::Public ||
         method.access == Access::Default)) {
      return true;
    }
  }
  for (const Type* iface : type->interfaces) {
    if (typeHasAccessibleMember(iface, name)) {
      return true;
    }
  }
  return typeHasAccessibleMember(type->base, name);
}

const std::set<std::string>& cppKeywords() {
  static const std::set<std::string> keywords = {
      "alignas",    "alignof",   "and",       "and_eq",   "asm",
      "auto",       "bitand",    "bitor",     "bool",     "break",
      "case",       "catch",     "char",      "char16_t", "char32_t",
      "class",      "compl",     "concept",   "const",    "consteval",
      "constexpr",  "constinit", "const_cast","continue", "co_await",
      "co_return",  "co_yield",  "decltype",  "default",  "delete",
      "do",         "double",    "dynamic_cast", "else",  "enum",
      "explicit",   "export",    "extern",    "false",    "float",
      "for",        "friend",    "goto",      "if",       "inline",
      "int",        "long",      "mutable",   "namespace","new",
      "noexcept",   "not",       "not_eq",    "nullptr",  "operator",
      "or",         "or_eq",     "override",  "private",  "protected",
      "public",     "register",  "reinterpret_cast", "requires", "return",
      "short",      "signed",    "sizeof",    "static",   "static_assert",
      "static_cast", "struct",   "switch",    "template", "this",
      "throw",      "true",      "try",       "typedef",  "typeid",
      "typename",   "union",     "unsigned",  "using",    "virtual",
      "void",       "volatile",  "wchar_t",   "while",    "xor",
      "xor_eq"};
  return keywords;
}

std::string smartPointerOpen(bool unique, bool share, bool weak) {
  if (unique) {
    return "std::unique_ptr<";
  }
  if (share) {
    return "std::shared_ptr<";
  }
  if (weak) {
    return "std::weak_ptr<";
  }
  return {};
}

std::string formatCppInteger(std::int64_t value, int radix) {
  if (radix != 2 && radix != 8 && radix != 16) {
    return std::to_string(value);
  }
  const bool negative = value < 0;
  std::uint64_t magnitude =
      negative ? static_cast<std::uint64_t>(-(value + 1)) + 1
               : static_cast<std::uint64_t>(value);
  const char* digits = "0123456789ABCDEF";
  std::string body;
  do {
    body.push_back(digits[magnitude % static_cast<std::uint64_t>(radix)]);
    magnitude /= static_cast<std::uint64_t>(radix);
  } while (magnitude != 0);
  std::reverse(body.begin(), body.end());
  std::string result;
  if (negative) {
    result.push_back('-');
  }
  if (radix == 16) {
    result += "0X";
  } else if (radix == 2) {
    result += "0B";
  } else {
    result.push_back('0');
  }
  result += body;
  return result;
}

/// 64-bit hex literal for a @Length(128) fix raw limb.
std::string formatCppHex64(std::uint64_t value) {
  std::ostringstream stream;
  stream << "0x" << std::hex << std::uppercase << std::setw(16)
         << std::setfill('0') << value << "ULL";
  return stream.str();
}

std::string escapeString(const std::string& text) {  std::string result;
  for (const char c : text) {
    switch (c) {
      case '\\':
        result += "\\\\";
        break;
      case '"':
        result += "\\\"";
        break;
      case '\n':
        result += "\\n";
        break;
      case '\t':
        result += "\\t";
        break;
      case '\r':
        result += "\\r";
        break;
      default:
        result += c;
        break;
    }
  }
  return result;
}

std::string charLiteral(char32_t value) {
  std::ostringstream stream;
  stream << "U'\\x" << std::hex << std::uppercase
         << static_cast<std::uint32_t>(value) << "'";
  return stream.str();
}

}  // namespace

CppEmitter::CppEmitter(const ModuleAst& module,
                       const std::map<std::string, Value>& constantValues,
                       std::ostream& out)
    : module_(module), constantValues_(constantValues), out_(out) {}

void CppEmitter::indent() {
  for (int i = 0; i < depth_; ++i) {
    out_ << "  ";
  }
}

void CppEmitter::line(const std::string& text) {
  indent();
  out_ << text << '\n';
}

std::string CppEmitter::sanitize(const std::string& name) const {
  if (cppKeywords().count(name) != 0) {
    return name + "_";
  }
  return name;
}

const Value* CppEmitter::constant(const std::string& name) const {
  const auto it = constantValues_.find(name);
  return it != constantValues_.end() ? &it->second : nullptr;
}

std::string CppEmitter::literal(const Value& value) const {
  switch (value.kind) {
    case Value::Kind::Void:
      return "void";
    case Value::Kind::Bool:
      return value.boolValue ? "true" : "false";
    case Value::Kind::Int:
      return "static_cast<std::int64_t>(" + std::to_string(value.intValue) + ")";
    case Value::Kind::Fraction: {
      std::ostringstream stream;
      stream << std::setprecision(17) << value.fractionValue;
      std::string text = stream.str();
      if (text.find('.') == std::string::npos &&
          text.find('e') == std::string::npos &&
          text.find('E') == std::string::npos) {
        text += ".0";
      }
      return text;
    }
    case Value::Kind::Char:
      return charLiteral(value.charValue);
    case Value::Kind::String:
      return "std::string(\"" + escapeString(value.stringValue) + "\")";
  }
  return "0";
}

std::string CppEmitter::cppTypeName(const Type* type) const {
  if (type == nullptr) {
    return "void";
  }
  if (type->kind == TypeKind::Pointer) {
    if (isFunctionPointerType(type)) {
      const Type* function = type->pointee;
      // `std::add_pointer_t<R(A...)>` names the raw function pointer while
      // still being usable as an ordinary declarator type before a variable,
      // field or parameter name (`R (*)(A...)` alone would need the name
      // inside the parentheses).
      std::string result = "std::add_pointer_t<" +
                           cppTypeName(function->returnType) + "(";
      for (std::size_t i = 0; i < function->alternatives.size(); ++i) {
        if (i != 0) {
          result += ", ";
        }
        result += cppTypeName(function->alternatives[i]);
      }
      result += ")>";
      return result;
    }
    return cppTypeName(type->pointee) + "*";
  }
  if (type->kind == TypeKind::Function) {
    std::string result =
        "std::function<" + cppTypeName(type->returnType) + "(";
    for (std::size_t i = 0; i < type->alternatives.size(); ++i) {
      if (i != 0) {
        result += ", ";
      }
      result += cppTypeName(type->alternatives[i]);
    }
    result += ")>";
    return result;
  }
  if (type->kind == TypeKind::Class || type->kind == TypeKind::Interface ||
      type->kind == TypeKind::Enum) {
    return sanitize(type->name);
  }
  if (type->kind == TypeKind::Queue) {
    return "std::deque<" + cppTypeName(type->pointee) + ">";
  }
  if (type->kind == TypeKind::Array) {
    return "std::array<" + cppTypeName(type->pointee) + ", " +
           std::to_string(type->arrayLength) + ">";
  }
  if (type->kind == TypeKind::ArrayView) {
    return "coord_rt::ArrayView<" + cppTypeName(type->pointee) + ">";
  }
  if (type->kind == TypeKind::Map) {
    return std::string(type->unordered ? "std::unordered_map<"
                                      : "std::map<") +
           cppTypeName(type->alternatives[0]) + ", " +
           cppTypeName(type->alternatives[1]) + ">";
  }
  if (type->kind == TypeKind::Set) {
    return std::string(type->unordered ? "std::unordered_set<"
                                      : "std::set<") +
           cppTypeName(type->pointee) + ">";
  }
  if (type->kind == TypeKind::Thread) {
    return "std::thread";
  }
  if (type->kind == TypeKind::ScopedThread) {
    return "std::jthread";
  }
  if (type->kind == TypeKind::Mutex) {
    return "std::mutex";
  }
  if (type->kind == TypeKind::TimedMutex) {
    return "std::timed_mutex";
  }
  if (type->kind == TypeKind::SharedMutex) {
    return "std::shared_mutex";
  }
  if (type->kind == TypeKind::ReentrantMutex) {
    return "std::recursive_mutex";
  }
  if (type->kind == TypeKind::ScopedLock) {
    return "std::lock_guard<std::mutex>";
  }
  if (type->kind == TypeKind::Atomic) {
    return "std::atomic<std::int64_t>";
  }
  if (type->kind == TypeKind::Fix) {
    return "coord_rt::Fix<" + std::to_string(type->power) + ", " +
           std::to_string(type->radix) + ", " + std::to_string(type->length) +
           ">";
  }
  if (type->kind == TypeKind::Complex) {
    return "coord_rt::Complex<" + cppTypeName(type->pointee) + ">";
  }
  const std::string& name = type->name;
  if (name == "integer") {
    return "std::int64_t";
  }
  if (name == "boolean" || name == "bool") {
    return "bool";
  }
  if (name == "character" || name == "char") {
    return "char32_t";
  }
  if (name == "string") {
    return "std::string";
  }
  if (name == "fix") {
    return "coord_rt::Fix<0, 10, 64>";
  }
  if (name == "float") {
    return "double";
  }
  if (name == "void") {
    return "void";
  }
  return sanitize(name);
}

std::string CppEmitter::typeToString(const TypeExpr* type) const {
  if (type == nullptr) {
    return "void";
  }
  switch (type->kind) {
    case TypeExprKind::Named: {
      // An active type parameter is emitted by name even when Sema resolved the
      // use to the concrete specialization type: the enclosing C++ template
      // re-deduces it.
      if (typeParams_.count(type->name) != 0) {
        return sanitize(type->name);
      }
      // A generic lambda lowered as a concrete closure: the type parameter is
      // replaced by its inferred specialization type.
      if (concreteTypeParams_.count(type->name) != 0 &&
          type->resolved != nullptr &&
          type->resolved->kind != TypeKind::Error) {
        if (type->resolved->kind == TypeKind::Reflector &&
            !type->resolved->alternatives.empty()) {
          return "coord_rt::Reflector<" +
                 cppTypeName(type->resolved->alternatives[0]) + ">";
        }
        return cppTypeName(type->resolved);
      }
      if (type->resolved != nullptr &&
          type->resolved->kind == TypeKind::Fix) {
        return cppTypeName(type->resolved);
      }
      if (type->resolved != nullptr &&
          type->resolved->kind == TypeKind::Complex) {
        return cppTypeName(type->resolved);
      }
      if (type->resolved != nullptr &&
          type->resolved->kind == TypeKind::Function) {
        return cppTypeName(type->resolved);
      }
      if (type->resolved != nullptr &&
          type->name.find('.') != std::string::npos) {
        return sanitize(type->resolved->name);
      }
      if (type->name == "Array" && type->args.size() == 1) {
        return "std::deque<" + typeToString(type->args[0].get()) + ">";
      }
      if (type->name == "ArrayView" && type->args.size() == 1) {
        return "coord_rt::ArrayView<" + typeToString(type->args[0].get()) +
               ">";
      }
      if (type->name == "Reflector" && type->args.size() == 1) {
        return "coord_rt::Reflector<" +
               typeToString(type->args[0].get()) + ">";
      }
      if ((type->name == "OrderedMap" || type->name == "UnorderedMap") &&
          type->args.size() == 2) {
        return std::string(type->name == "UnorderedMap" ? "std::unordered_map<"
                                                        : "std::map<") +
               typeToString(type->args[0].get()) + ", " +
               typeToString(type->args[1].get()) + ">";
      }
      if ((type->name == "OrderedSet" || type->name == "UnorderedSet") &&
          type->args.size() == 1) {
        return std::string(type->name == "UnorderedSet" ? "std::unordered_set<"
                                                        : "std::set<") +
               typeToString(type->args[0].get()) + ">";
      }
      static const std::map<std::string, std::string> builtins = {
          {"void", "void"},
          {"bool", "bool"},
          {"integer", "std::int64_t"},
          {"i8", "std::int8_t"},
          {"i16", "std::int16_t"},
          {"i32", "std::int32_t"},
          {"i64", "std::int64_t"},
          {"u8", "std::uint8_t"},
          {"u16", "std::uint16_t"},
          {"u32", "std::uint32_t"},
          {"u64", "std::uint64_t"},
          {"isize", "std::ptrdiff_t"},
          {"usize", "std::size_t"},
          {"f32", "float"},
          {"f64", "double"},
          {"fix", "coord_rt::Fix<0, 10, 64>"},
          {"float", "double"},
          {"record", "coord_rt::Record"},
          {"Record", "coord_rt::Record"},
          {"Integer", "std::int64_t"},
          {"String", "std::string"},
          {"Character", "char32_t"},
          {"Boolean", "bool"},
          {"Float", "double"},
          {"Fix", "coord_rt::Fix<0, 10, 64>"},
          {"integer", "std::int64_t"},
          {"character", "char32_t"},
          {"boolean", "bool"},
          {"Thread", "std::thread"},
          {"ScopedThread", "std::jthread"},
          {"Mutex", "std::mutex"},
          {"TimedMutex", "std::timed_mutex"},
          {"SharedMutex", "std::shared_mutex"},
          {"ReentrantMutex", "std::recursive_mutex"},
          {"ScopedLock", "std::lock_guard<std::mutex>"},
          {"Atomic", "std::atomic<std::int64_t>"},
          {"Enumeration", "std::int64_t"},
          {"char", "char32_t"},
          {"string", "std::string"},
          {"Description", "std::string"},
      };
      const auto it = builtins.find(type->name);
      if (it != builtins.end()) {
        return it->second;
      }
      return sanitize(type->name);
    }
    case TypeExprKind::Pointer:
      if (type->resolved != nullptr && isFunctionPointerType(type->resolved)) {
        return cppTypeName(type->resolved);
      }
      return typeToString(type->inner.get()) + "*";
    case TypeExprKind::Ref:
      return (type->constRef ? "const " : "") +
             typeToString(type->inner.get()) + "&";
    case TypeExprKind::Const:
      return "const " + typeToString(type->inner.get());
    case TypeExprKind::Array: {
      std::string length = "0";
      if (type->arraySize != nullptr &&
          type->arraySize->kind == ExprKind::IntLit) {
        length = std::to_string(type->arraySize->intValue);
      }
      return "std::array<" + typeToString(type->inner.get()) + ", " + length +
             ">";
    }
    case TypeExprKind::Function: {
      std::string parameters;
      for (std::size_t i = 0; i < type->args.size(); ++i) {
        if (i != 0) {
          parameters += ", ";
        }
        parameters += typeToString(type->args[i].get());
      }
      return "std::function<" + typeToString(type->returnType.get()) + "(" +
             parameters + ")>";
    }
    case TypeExprKind::Union:
    case TypeExprKind::Intersect:
      return "void*";
  }
  return "void";
}

void CppEmitter::emitAnnotations(
    const std::vector<AnnotationUse>& annotations) {
  if (annotations.empty()) {
    return;
  }
  out_ << "// annotations:";
  for (const AnnotationUse& use : annotations) {
    out_ << " @" << use.name;
    if (!use.args.empty()) {
      out_ << '(';
      for (std::size_t i = 0; i < use.args.size(); ++i) {
        if (i != 0) {
          out_ << ", ";
        }
        const Expr* arg = use.args[i].get();
        if (arg == nullptr) {
          out_ << "?";
        } else if (arg->kind == ExprKind::Name) {
          out_ << arg->name;
        } else if (arg->kind == ExprKind::StringLit) {
          out_ << '"' << arg->stringValue << '"';
        } else if (arg->kind == ExprKind::IntLit) {
          out_ << arg->intValue;
        } else if (arg->kind == ExprKind::BoolLit) {
          out_ << (arg->boolValue ? "true" : "false");
        } else {
          out_ << "...";
        }
      }
      out_ << ')';
    }
  }
  out_ << '\n';
}

void CppEmitter::emitInheritedAnnotations(const Decl& decl) {
  if (decl.inheritedAnnotationNames.empty()) {
    return;
  }
  out_ << "// inherited annotations:";
  for (const std::string& name : decl.inheritedAnnotationNames) {
    out_ << " @" << name;
  }
  out_ << '\n';
}

void CppEmitter::emitReturnType(const Decl& decl) {
  if (decl.isResult || decl.isExpect) {
    out_ << (decl.isExpect ? "coord_rt::Expect<" : "coord_rt::Result<");
  }
  const bool smart = decl.isUnique || decl.isShare || decl.isWeak;
  if (smart) {
    out_ << smartPointerOpen(decl.isUnique, decl.isShare, decl.isWeak);
  }
  emitStorageType(decl.type.get(), decl.isUnsigned, decl.length);
  if (smart) {
    out_ << '>';
  }
  if (decl.isResult || decl.isExpect) {
    out_ << '>';
  }
}

void CppEmitter::emitStorageType(const TypeExpr* type, bool isUnsigned,
                                 int length) {
  if (type == nullptr || type->resolved == nullptr) {
    emitType(type);
    return;
  }
  // A storage declaration written with an active type parameter (`T local;`)
  // keeps the C++ template parameter even though Sema resolved the
  // specialization to a concrete type.
  if (type->kind == TypeExprKind::Named &&
      typeParams_.count(type->name) != 0) {
    out_ << sanitize(type->name);
    return;
  }
  if (type->resolved != nullptr &&
      type->resolved->kind == TypeKind::Fix) {
    out_ << cppTypeName(type->resolved);
    return;
  }
  if (type->resolved != nullptr &&
      type->resolved->kind == TypeKind::Complex) {
    out_ << cppTypeName(type->resolved);
    return;
  }
  const std::string& name = type->resolved->name;
  if (name == "integer") {
    const int bits = length != 0 ? length : 64;
    if (bits == 128) {
      out_ << (isUnsigned ? "coord_rt::UInt128" : "coord_rt::Int128");
      return;
    }
    out_ << (isUnsigned ? "std::uint" : "std::int") << bits << "_t";
    return;
  }
  if (name == "character") {
    const int bits = length != 0 ? length : 32;
    if (bits == 8) {
      out_ << "char8_t";
    } else if (bits == 16) {
      out_ << "char16_t";
    } else {
      out_ << "char32_t";
    }
    return;
  }
  if (name == "float") {
    out_ << "double";
    return;
  }
  if (name == "boolean") {
    out_ << "bool";
    return;
  }
  emitType(type);
}

void CppEmitter::emitType(const TypeExpr* type) { out_ << typeToString(type); }

void CppEmitter::emitPrelude() {
  out_ << "// Generated by coorc from a .coo module. Do not edit.\n";
  out_ << "// RAII: members are destroyed by C++ in reverse declaration order;\n";
  out_ << "//       ~this.member; declarations are erased to avoid a double\n";
  out_ << "//       destruction.\n\n";
  out_ << "#include <algorithm>\n";
  out_ << "#include <array>\n";
  out_ << "#include <cstddef>\n";
  out_ << "#include <cstdlib>\n";
  out_ << "#include <deque>\n";
  out_ << "#include <filesystem>\n";
  out_ << "#include <map>\n";
  out_ << "#include <memory>\n";
  out_ << "#include <set>\n";
  out_ << "#include <unordered_map>\n";
  out_ << "#include <unordered_set>\n";
  out_ << "#include <utility>\n";
  out_ << "#include <cstdint>\n";
  out_ << "#include <cmath>\n";
  out_ << "#if defined(_MSC_VER)\n";
  out_ << "#include <intrin.h>\n";
  out_ << "#endif\n";
  out_ << "#include <iostream>\n";
  out_ << "#include <string>\n";
  out_ << "#include <cstring>\n";
  out_ << "#include <type_traits>\n";
  out_ << "#include <limits>\n";
  out_ << "#include <vector>\n";
  out_ << "#include <functional>\n";
  out_ << "#include <fstream>\n";
  out_ << "#include <chrono>\n";
  out_ << "#include <thread>\n";
  out_ << "#include <mutex>\n";
  out_ << "#include <shared_mutex>\n";
  out_ << "#include <atomic>\n";
  out_ << "#include <cstdio>\n";
  out_ << "#include <utility>\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "#ifndef WIN32_LEAN_AND_MEAN\n";
  out_ << "#define WIN32_LEAN_AND_MEAN\n";
  out_ << "#endif\n";
  out_ << "#ifndef NOMINMAX\n";
  out_ << "#define NOMINMAX\n";
  out_ << "#endif\n";
  out_ << "#include <windows.h>\n";
  out_ << "#else\n";
  out_ << "#include <unistd.h>\n";
  out_ << "#endif\n\n";
  out_ << "namespace coord_rt {\n";
  out_ << "template <class T>\n";
  out_ << "T& proxyHandler() {\n";
  out_ << "  static T instance;\n";
  out_ << "  return instance;\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "std::map<const void*, T>& proxyHandlers() {\n";
  out_ << "  static std::map<const void*, T> instances;\n";
  out_ << "  return instances;\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "T& proxyHandler(const void* object) {\n";
  out_ << "  return proxyHandlers<T>()[object];\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "void proxyRelease(const void* object) {\n";
  out_ << "  proxyHandlers<T>().erase(object);\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "struct Reflector {};\n";
  out_ << "}  // namespace coord_rt\n";
  out_ << "namespace coord_meta {\n";
  out_ << "bool hasAnnotation(const std::string& declaration,\n";
  out_ << "                   const std::string& annotation);\n";
  out_ << "}  // namespace coord_meta\n";
  out_ << "namespace coord_rt {\n";
  out_ << "struct UInt128 {\n";
  out_ << "  std::uint64_t lo = 0;\n";
  out_ << "  std::uint64_t hi = 0;\n";
  out_ << "  UInt128() = default;\n";
  out_ << "  template <class T,\n";
  out_ << "            class = std::enable_if_t<std::is_integral_v<T>>>\n";
  out_ << "  UInt128(T value) : lo(static_cast<std::uint64_t>(value)) {}\n";
  out_ << "};\n";
  out_ << "using Int128 = UInt128;\n";
  out_ << "inline UInt128 operator+(const UInt128& a, const UInt128& b) {\n";
  out_ << "  UInt128 r;\n";
  out_ << "  r.lo = a.lo + b.lo;\n";
  out_ << "  r.hi = a.hi + b.hi + (r.lo < a.lo ? 1 : 0);\n";
  out_ << "  return r;\n";
  out_ << "}\n";
  out_ << "inline UInt128 operator-(const UInt128& a, const UInt128& b) {\n";
  out_ << "  UInt128 r;\n";
  out_ << "  r.lo = a.lo - b.lo;\n";
  out_ << "  r.hi = a.hi - b.hi - (a.lo < b.lo ? 1 : 0);\n";
  out_ << "  return r;\n";
  out_ << "}\n";
  out_ << "inline UInt128 operator*(const UInt128& a, const UInt128& b) {\n";
  out_ << "  const std::uint64_t a0 = a.lo & 0xffffffffULL;\n";
  out_ << "  const std::uint64_t a1 = a.lo >> 32;\n";
  out_ << "  const std::uint64_t b0 = b.lo & 0xffffffffULL;\n";
  out_ << "  const std::uint64_t b1 = b.lo >> 32;\n";
  out_ << "  const std::uint64_t p00 = a0 * b0;\n";
  out_ << "  const std::uint64_t p01 = a0 * b1;\n";
  out_ << "  const std::uint64_t p10 = a1 * b0;\n";
  out_ << "  const std::uint64_t p11 = a1 * b1;\n";
  out_ << "  const std::uint64_t mid = (p00 >> 32) + (p01 & 0xffffffffULL) +\n";
  out_ << "                            (p10 & 0xffffffffULL);\n";
  out_ << "  UInt128 r;\n";
  out_ << "  r.lo = (p00 & 0xffffffffULL) | (mid << 32);\n";
  out_ << "  r.hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32) +\n";
  out_ << "         a.hi * b.lo + a.lo * b.hi;\n";
  out_ << "  return r;\n";
  out_ << "}\n";
  out_ << "inline UInt128 operator/(const UInt128& a, const UInt128& b);\n";
  out_ << "inline UInt128 operator%(const UInt128& a, const UInt128& b);\n";
  out_ << "inline bool operator<(const UInt128& a, const UInt128& b);\n";
  out_ << "inline UInt128 operator/(const UInt128& a, const UInt128& b) {\n";
  out_ << "  UInt128 quotient;\n";
  out_ << "  UInt128 remainder;\n";
  out_ << "  for (int bit = 127; bit >= 0; --bit) {\n";
  out_ << "    remainder = remainder + remainder;\n";
  out_ << "    const std::uint64_t next =\n";
  out_ << "        bit < 64 ? ((a.lo >> bit) & 1ULL)\n";
  out_ << "                 : ((a.hi >> (bit - 64)) & 1ULL);\n";
  out_ << "    if (next != 0) remainder = remainder + UInt128(1);\n";
  out_ << "    if (!(remainder < b)) {\n";
  out_ << "      remainder = remainder - b;\n";
  out_ << "      if (bit < 64) quotient.lo |= (1ULL << bit);\n";
  out_ << "      else quotient.hi |= (1ULL << (bit - 64));\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  return quotient;\n";
  out_ << "}\n";
  out_ << "inline UInt128 operator%(const UInt128& a, const UInt128& b) {\n";
  out_ << "  UInt128 remainder;\n";
  out_ << "  for (int bit = 127; bit >= 0; --bit) {\n";
  out_ << "    remainder = remainder + remainder;\n";
  out_ << "    const std::uint64_t next =\n";
  out_ << "        bit < 64 ? ((a.lo >> bit) & 1ULL)\n";
  out_ << "                 : ((a.hi >> (bit - 64)) & 1ULL);\n";
  out_ << "    if (next != 0) remainder = remainder + UInt128(1);\n";
  out_ << "    if (!(remainder < b)) remainder = remainder - b;\n";
  out_ << "  }\n";
  out_ << "  return remainder;\n";
  out_ << "}\n";
  out_ << "inline UInt128 operator<<(const UInt128& value, int amount) {\n";
  out_ << "  if (amount <= 0) return value;\n";
  out_ << "  if (amount >= 128) return UInt128{};\n";
  out_ << "  UInt128 result;\n";
  out_ << "  if (amount < 64) {\n";
  out_ << "    result.lo = value.lo << amount;\n";
  out_ << "    result.hi = (value.hi << amount) |\n";
  out_ << "                (value.lo >> (64 - amount));\n";
  out_ << "  } else {\n";
  out_ << "    result.lo = 0;\n";
  out_ << "    result.hi = value.lo << (amount - 64);\n";
  out_ << "  }\n";
  out_ << "  return result;\n";
  out_ << "}\n";
  out_ << "inline UInt128 operator>>(const UInt128& value, int amount) {\n";
  out_ << "  if (amount <= 0) return value;\n";
  out_ << "  if (amount >= 128) return UInt128{};\n";
  out_ << "  UInt128 result;\n";
  out_ << "  if (amount < 64) {\n";
  out_ << "    result.lo = (value.lo >> amount) |\n";
  out_ << "                (value.hi << (64 - amount));\n";
  out_ << "    result.hi = value.hi >> amount;\n";
  out_ << "  } else {\n";
  out_ << "    result.lo = value.hi >> (amount - 64);\n";
  out_ << "    result.hi = 0;\n";
  out_ << "  }\n";
  out_ << "  return result;\n";
  out_ << "}\n";
  out_ << "inline bool operator==(const UInt128& a, const UInt128& b) {\n";
  out_ << "  return a.lo == b.lo && a.hi == b.hi;\n";
  out_ << "}\n";
  out_ << "inline bool operator!=(const UInt128& a, const UInt128& b) {\n";
  out_ << "  return !(a == b);\n";
  out_ << "}\n";
  out_ << "inline bool operator<(const UInt128& a, const UInt128& b) {\n";
  out_ << "  return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo);\n";
  out_ << "}\n";
  out_ << "inline std::uint32_t divMod10(UInt128& value) {\n";
  out_ << "  std::uint32_t words[4];\n";
  out_ << "  std::uint64_t remainder = 0;\n";
  out_ << "  for (int i = 3; i >= 0; --i) {\n";
  out_ << "    const std::uint64_t word =\n";
  out_ << "        i >= 2 ? ((value.hi >> ((i - 2) * 32)) & 0xffffffffULL)\n";
  out_ << "               : ((value.lo >> (i * 32)) & 0xffffffffULL);\n";
  out_ << "    const std::uint64_t current = (remainder << 32) | word;\n";
  out_ << "    words[i] = static_cast<std::uint32_t>(current / 10);\n";
  out_ << "    remainder = current % 10;\n";
  out_ << "  }\n";
  out_ << "  value.lo = (static_cast<std::uint64_t>(words[1]) << 32) |\n";
  out_ << "             words[0];\n";
  out_ << "  value.hi = (static_cast<std::uint64_t>(words[3]) << 32) |\n";
  out_ << "             words[2];\n";
  out_ << "  return static_cast<std::uint32_t>(remainder);\n";
  out_ << "}\n";
  out_ << "inline std::string toString(const UInt128& value) {\n";
  out_ << "  if (value.lo == 0 && value.hi == 0) return \"0\";\n";
  out_ << "  UInt128 copy = value;\n";
  out_ << "  std::string digits;\n";
  out_ << "  while (copy.lo != 0 || copy.hi != 0) {\n";
  out_ << "    digits.push_back(static_cast<char>('0' + divMod10(copy)));\n";
  out_ << "  }\n";
  out_ << "  return std::string(digits.rbegin(), digits.rend());\n";
  out_ << "}\n";
  out_ << "inline std::ostream& operator<<(std::ostream& os,\n";
  out_ << "                                 const UInt128& value) {\n";
  out_ << "  return os << toString(value);\n";
  out_ << "}\n";
  out_ << "inline void print(const std::string& value) {\n";
  out_ << "  std::cout << value << '\\n';\n";
  out_ << "}\n";
  out_ << "inline void print(bool value) {\n";
  out_ << "  std::cout << (value ? \"true\" : \"false\") << '\\n';\n";
  out_ << "}\n";
  out_ << "inline void print(char32_t value) {\n";
  out_ << "  std::cout << static_cast<std::uint32_t>(value) << '\\n';\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "void print(const T& value) {\n";
  out_ << "  if constexpr (std::is_enum_v<T>) {\n";
  out_ << "    std::cout << static_cast<std::int64_t>(value) << '\\n';\n";
  out_ << "  } else if constexpr (std::is_integral_v<T> &&\n";
  out_ << "                     sizeof(T) < sizeof(int)) {\n";
  out_ << "    std::cout << static_cast<long long>(value) << '\\n';\n";
  out_ << "  } else {\n";
  out_ << "    std::cout << value << '\\n';\n";
  out_ << "  }\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "T& optionalGet(T* pointer) {\n";
  out_ << "  if (pointer == nullptr) std::abort();\n";
  out_ << "  return *pointer;\n";
  out_ << "}\n";
  out_ << "template <class P>\n";
  out_ << "auto optionalAbort(P&& pointer, const char* message)\n";
  out_ << "    -> decltype(*pointer) {\n";
  out_ << "  if (!pointer) {\n";
  out_ << "    std::cerr << message << '\\n';\n";
  out_ << "    std::abort();\n";
  out_ << "  }\n";
  out_ << "  return *pointer;\n";
  out_ << "}\n";
  out_ << "template <class P>\n";
  out_ << "void optionalCheck(P&& pointer, const char* message) {\n";
  out_ << "  if (!pointer) {\n";
  out_ << "    std::cerr << message << '\\n';\n";
  out_ << "    std::abort();\n";
  out_ << "  }\n";
  out_ << "}\n";
  out_ << "template <class M>\n";
  out_ << "bool timedLockFor(M& mutex, std::int64_t milliseconds) {\n";
  out_ << "  if (milliseconds < 0) {\n";
  out_ << "    std::cerr << \"tryLockFor requires a non-negative duration in "
            "milliseconds\\n\";\n";
  out_ << "    std::abort();\n";
  out_ << "  }\n";
  out_ << "  return "
            "mutex.try_lock_for(std::chrono::milliseconds(milliseconds));\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "T checkedNeg(T value, const char* message) {\n";
  out_ << "  if constexpr (std::is_signed_v<T>) {\n";
  out_ << "    if (value == std::numeric_limits<T>::min()) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  return static_cast<T>(-value);\n";
  out_ << "}\n";
  out_ << "[[noreturn]] inline void integerOverflow() {\n";
  out_ << "  std::cerr << \"integer overflow\\n\";\n";
  out_ << "  std::abort();\n";
  out_ << "}\n";
  out_ << "[[noreturn]] inline void integerDomain() {\n";
  out_ << "  std::cerr << \"integer domain error\\n\";\n";
  out_ << "  std::abort();\n";
  out_ << "}\n";
  out_ << "inline std::int64_t integerAbsolute(std::int64_t value) {\n";
  out_ << "  if (value == std::numeric_limits<std::int64_t>::min()) {\n";
  out_ << "    integerOverflow();\n";
  out_ << "  }\n";
  out_ << "  return value < 0 ? -value : value;\n";
  out_ << "}\n";
  out_ << "inline std::int64_t integerNegative(std::int64_t value) {\n";
  out_ << "  return checkedNeg(value, \"integer overflow\");\n";
  out_ << "}\n";
  out_ << "inline double integerPowerAsBase(std::int64_t base,\n";
  out_ << "                                 double exponent) {\n";
  out_ << "  if (base == 0 && exponent < 0.0) integerDomain();\n";
  out_ << "  const double result =\n";
  out_ << "      std::pow(static_cast<double>(base), exponent);\n";
  out_ << "  if (std::isnan(result)) integerDomain();\n";
  out_ << "  if (std::isinf(result)) integerOverflow();\n";
  out_ << "  return result;\n";
  out_ << "}\n";
  out_ << "inline double integerPowerAsBase(std::int64_t base,\n";
  out_ << "                                 std::int64_t exponent) {\n";
  out_ << "  return integerPowerAsBase(base, static_cast<double>(exponent));\n";
  out_ << "}\n";
  out_ << "inline double integerPowerAsExponential(std::int64_t exponent,\n";
  out_ << "                                        std::int64_t base) {\n";
  out_ << "  return integerPowerAsBase(base, exponent);\n";
  out_ << "}\n";
  out_ << "inline double integerPowerAsExponential(std::int64_t exponent,\n";
  out_ << "                                        double base) {\n";
  out_ << "  if (base == 0.0 && exponent < 0) integerDomain();\n";
  out_ << "  const double result = std::pow(base, static_cast<double>(exponent));\n";
  out_ << "  if (std::isnan(result)) integerDomain();\n";
  out_ << "  if (std::isinf(result)) integerOverflow();\n";
  out_ << "  return result;\n";
  out_ << "}\n";
  out_ << "inline double integerLogAsBase(std::int64_t value,\n";
  out_ << "                              double base) {\n";
  out_ << "  if (value <= 0 || !(base > 0.0) || base == 1.0) integerDomain();\n";
  out_ << "  return std::log(static_cast<double>(value)) / std::log(base);\n";
  out_ << "}\n";
  out_ << "inline double integerLogAsBase(std::int64_t value,\n";
  out_ << "                              std::int64_t base) {\n";
  out_ << "  return integerLogAsBase(value, static_cast<double>(base));\n";
  out_ << "}\n";
  out_ << "inline double integerLogAsExponential(std::int64_t value) {\n";
  out_ << "  if (value <= 0) integerDomain();\n";
  out_ << "  return std::log(static_cast<double>(value));\n";
  out_ << "}\n";
  out_ << "template <class A, class B,\n";
  out_ << "          class = std::enable_if_t<\n";
  out_ << "              !std::is_same_v<std::decay_t<A>, UInt128> &&\n";
  out_ << "              !std::is_same_v<std::decay_t<B>, UInt128>>>\n";
  out_ << "auto checkedAdd(A a, B b, const char* message)\n";
  out_ << "    -> std::common_type_t<A, B> {\n";
  out_ << "  using R = std::common_type_t<A, B>;\n";
  out_ << "  const R x = static_cast<R>(a);\n";
  out_ << "  const R y = static_cast<R>(b);\n";
  out_ << "  if constexpr (std::is_unsigned_v<R>) {\n";
  out_ << "    if (y > std::numeric_limits<R>::max() - x) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "  } else {\n";
  out_ << "    if (y > 0 && x > std::numeric_limits<R>::max() - y) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "    if (y < 0 && x < std::numeric_limits<R>::min() - y) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  return static_cast<R>(x + y);\n";
  out_ << "}\n";
  out_ << "template <class A, class B,\n";
  out_ << "          class = std::enable_if_t<\n";
  out_ << "              !std::is_same_v<std::decay_t<A>, UInt128> &&\n";
  out_ << "              !std::is_same_v<std::decay_t<B>, UInt128>>>\n";
  out_ << "auto checkedSub(A a, B b, const char* message)\n";
  out_ << "    -> std::common_type_t<A, B> {\n";
  out_ << "  using R = std::common_type_t<A, B>;\n";
  out_ << "  const R x = static_cast<R>(a);\n";
  out_ << "  const R y = static_cast<R>(b);\n";
  out_ << "  if constexpr (std::is_unsigned_v<R>) {\n";
  out_ << "    if (y > x) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "  } else {\n";
  out_ << "    if (y > 0 && x < std::numeric_limits<R>::min() + y) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "    if (y < 0 && x > std::numeric_limits<R>::max() + y) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  return static_cast<R>(x - y);\n";
  out_ << "}\n";
  out_ << "template <class A, class B,\n";
  out_ << "          class = std::enable_if_t<\n";
  out_ << "              !std::is_same_v<std::decay_t<A>, UInt128> &&\n";
  out_ << "              !std::is_same_v<std::decay_t<B>, UInt128>>>\n";
  out_ << "auto checkedMul(A a, B b, const char* message)\n";
  out_ << "    -> std::common_type_t<A, B> {\n";
  out_ << "  using R = std::common_type_t<A, B>;\n";
  out_ << "  const R x = static_cast<R>(a);\n";
  out_ << "  const R y = static_cast<R>(b);\n";
  out_ << "  if constexpr (std::is_unsigned_v<R>) {\n";
  out_ << "    if (x != 0 && y > std::numeric_limits<R>::max() / x) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "  } else {\n";
  out_ << "    if (x != 0 && y != 0) {\n";
  out_ << "      if ((x == -1 && y == std::numeric_limits<R>::min()) ||\n";
  out_ << "          (y == -1 && x == std::numeric_limits<R>::min())) {\n";
  out_ << "        std::cerr << message << '\\n'; std::abort();\n";
  out_ << "      }\n";
  out_ << "      if (x > 0) {\n";
  out_ << "        if (y > 0 ? x > std::numeric_limits<R>::max() / y\n";
  out_ << "                  : y < std::numeric_limits<R>::min() / x) {\n";
  out_ << "          std::cerr << message << '\\n'; std::abort();\n";
  out_ << "        }\n";
  out_ << "      } else {\n";
  out_ << "        if (y > 0 ? x < std::numeric_limits<R>::min() / y\n";
  out_ << "                  : y < std::numeric_limits<R>::max() / x) {\n";
  out_ << "          std::cerr << message << '\\n'; std::abort();\n";
  out_ << "        }\n";
  out_ << "      }\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  return static_cast<R>(x * y);\n";
  out_ << "}\n";
  out_ << "inline UInt128 checkedAdd(UInt128 a, UInt128 b, const char* message) {\n";
  out_ << "  const UInt128 result = a + b;\n";
  out_ << "  if (result < a) {\n";
  out_ << "    std::cerr << message << '\\n'; std::abort();\n";
  out_ << "  }\n";
  out_ << "  return result;\n";
  out_ << "}\n";
  out_ << "inline UInt128 checkedSub(UInt128 a, UInt128 b, const char* message) {\n";
  out_ << "  if (a < b) {\n";
  out_ << "    std::cerr << message << '\\n'; std::abort();\n";
  out_ << "  }\n";
  out_ << "  return a - b;\n";
  out_ << "}\n";
  out_ << "inline UInt128 checkedMul(UInt128 a, UInt128 b, const char* message) {\n";
  out_ << "  const UInt128 result = a * b;\n";
  out_ << "  if (!(a == UInt128(0)) && !((result / a) == b)) {\n";
  out_ << "    std::cerr << message << '\\n'; std::abort();\n";
  out_ << "  }\n";
  out_ << "  return result;\n";
  out_ << "}\n";
  out_ << "template <class A, class B>\n";
  out_ << "auto checkedDiv(A a, B b, const char* message) -> decltype(a / b) {\n";
  out_ << "  if (b == 0) { std::cerr << message << '\\n'; std::abort(); }\n";
  out_ << "  if constexpr (std::is_signed_v<A> && std::is_signed_v<B>) {\n";
  out_ << "    if (a == std::numeric_limits<A>::min() && b == -1) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  return a / b;\n";
  out_ << "}\n";
  out_ << "template <class A, class B>\n";
  out_ << "auto checkedMod(A a, B b, const char* message) -> decltype(a % b) {\n";
  out_ << "  if (b == 0) { std::cerr << message << '\\n'; std::abort(); }\n";
  out_ << "  if constexpr (std::is_signed_v<A> && std::is_signed_v<B>) {\n";
  out_ << "    if (a == std::numeric_limits<A>::min() && b == -1) return 0;\n";
  out_ << "  }\n";
  out_ << "  return a % b;\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "T& checkedInc(T& value, int delta, const char* message) {\n";
  out_ << "  value = checkedAdd(value, delta, message);\n";
  out_ << "  return value;\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "T checkedPostInc(T& value, int delta, const char* message) {\n";
  out_ << "  T previous = value;\n";
  out_ << "  value = checkedAdd(value, delta, message);\n";
  out_ << "  return previous;\n";
  out_ << "}\n";
  out_ << "template <class T, class U>\n";
  out_ << "T& checkedAddAssign(T& target, U value, const char* message) {\n";
  out_ << "  target = checkedAdd(target, value, message);\n";
  out_ << "  return target;\n";
  out_ << "}\n";
  out_ << "template <class T, class U>\n";
  out_ << "T& checkedSubAssign(T& target, U value, const char* message) {\n";
  out_ << "  target = checkedSub(target, value, message);\n";
  out_ << "  return target;\n";
  out_ << "}\n";
  out_ << "template <class T, class U>\n";
  out_ << "T& checkedMulAssign(T& target, U value, const char* message) {\n";
  out_ << "  target = checkedMul(target, value, message);\n";
  out_ << "  return target;\n";
  out_ << "}\n";
  out_ << "template <class T, class U>\n";
  out_ << "T& checkedDivAssign(T& target, U value, const char* message) {\n";
  out_ << "  target = checkedDiv(target, value, message);\n";
  out_ << "  return target;\n";
  out_ << "}\n";
  out_ << "template <class T, class U>\n";
  out_ << "T& checkedModAssign(T& target, U value, const char* message) {\n";
  out_ << "  target = checkedMod(target, value, message);\n";
  out_ << "  return target;\n";
  out_ << "}\n";
  out_ << "inline UInt128 checkedShl(UInt128 value, std::int64_t amount,\n";
  out_ << "                           const char* message) {\n";
  out_ << "  if (amount < 0 || amount >= 128) {\n";
  out_ << "    std::cerr << message << '\\n'; std::abort();\n";
  out_ << "  }\n";
  out_ << "  const UInt128 shifted = value << static_cast<int>(amount);\n";
  out_ << "  if (!((shifted >> static_cast<int>(amount)) == value)) {\n";
  out_ << "    std::cerr << message << '\\n'; std::abort();\n";
  out_ << "  }\n";
  out_ << "  return shifted;\n";
  out_ << "}\n";
  out_ << "inline UInt128 checkedShr(UInt128 value, std::int64_t amount,\n";
  out_ << "                           const char* message) {\n";
  out_ << "  if (amount < 0 || amount >= 128) {\n";
  out_ << "    std::cerr << message << '\\n'; std::abort();\n";
  out_ << "  }\n";
  out_ << "  return value >> static_cast<int>(amount);\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "T checkedShl(T value, std::int64_t amount, const char* message) {\n";
  out_ << "  if (amount < 0 || amount >= std::numeric_limits<T>::digits) {\n";
  out_ << "    std::cerr << message << '\\n'; std::abort();\n";
  out_ << "  }\n";
  out_ << "  if constexpr (std::is_signed_v<T>) {\n";
  out_ << "    if (value < 0) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  using U = std::make_unsigned_t<T>;\n";
  out_ << "  const U original = static_cast<U>(value);\n";
  out_ << "  const U shifted = static_cast<U>(original << amount);\n";
  out_ << "  if (static_cast<U>(shifted >> amount) != original) {\n";
  out_ << "    std::cerr << message << '\\n'; std::abort();\n";
  out_ << "  }\n";
  out_ << "  if constexpr (std::is_signed_v<T>) {\n";
  out_ << "    if (shifted > static_cast<U>(std::numeric_limits<T>::max())) {\n";
  out_ << "      std::cerr << message << '\\n'; std::abort();\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  return static_cast<T>(shifted);\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "T checkedShr(T value, std::int64_t amount, const char* message) {\n";
  out_ << "  if (amount < 0 || amount >= std::numeric_limits<T>::digits) {\n";
  out_ << "    std::cerr << message << '\\n'; std::abort();\n";
  out_ << "  }\n";
  out_ << "  return static_cast<T>(value >> amount);\n";
  out_ << "}\n";
  out_ << "struct ShareRegistryEntry {\n";
  out_ << "  std::weak_ptr<void> weak;\n";
  out_ << "};\n";
  out_ << "inline std::vector<ShareRegistryEntry>& shareRegistry() {\n";
  out_ << "  static std::vector<ShareRegistryEntry> registry;\n";
  out_ << "  return registry;\n";
  out_ << "}\n";
  out_ << "inline std::unordered_map<void*, std::vector<void*>>& shareEdges() {\n";
  out_ << "  static std::unordered_map<void*, std::vector<void*>> edges;\n";
  out_ << "  return edges;\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "void* shareObjectAddress(T& value) { return &value; }\n";
  out_ << "template <class T>\n";
  out_ << "void* shareObjectAddress(std::shared_ptr<T>& value) {\n";
  out_ << "  return value.get();\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "void* shareObjectAddress(const std::shared_ptr<T>& value) {\n";
  out_ << "  return value.get();\n";
  out_ << "}\n";
  out_ << "inline void recordShareEdge(void* from, void* to) {\n";
  out_ << "  if (from == nullptr) return;\n";
  out_ << "  if (to == nullptr) {\n";
  out_ << "    shareEdges().erase(from);\n";
  out_ << "    return;\n";
  out_ << "  }\n";
  out_ << "  auto& edges = shareEdges()[from];\n";
  out_ << "  if (std::find(edges.begin(), edges.end(), to) == edges.end()) {\n";
  out_ << "    edges.push_back(to);\n";
  out_ << "  }\n";
  out_ << "}\n";
  out_ << "template <class T, class... Args>\n";
  out_ << "std::shared_ptr<T> makeShared(Args&&... args) {\n";
  out_ << "  auto value = std::make_shared<T>(std::forward<Args>(args)...);\n";
  out_ << "  shareRegistry().push_back(ShareRegistryEntry{value});\n";
  out_ << "  return value;\n";
  out_ << "}\n";
  out_ << "inline void reportShareLeaks() {\n";
  out_ << "  std::unordered_map<void*, std::weak_ptr<void>> live;\n";
  out_ << "  for (const auto& entry : shareRegistry()) {\n";
  out_ << "    if (auto locked = entry.weak.lock()) {\n";
  out_ << "      live[locked.get()] = entry.weak;\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  std::unordered_map<void*, int> color;\n";
  out_ << "  bool cycle = false;\n";
  out_ << "  std::function<void(void*)> visit = [&](void* node) {\n";
  out_ << "    color[node] = 1;\n";
  out_ << "    const auto found = shareEdges().find(node);\n";
  out_ << "    if (found != shareEdges().end()) {\n";
  out_ << "      for (void* next : found->second) {\n";
  out_ << "        if (live.find(next) == live.end()) continue;\n";
  out_ << "        const int state = color[next];\n";
  out_ << "        if (state == 1) cycle = true;\n";
  out_ << "        else if (state == 0) visit(next);\n";
  out_ << "      }\n";
  out_ << "    }\n";
  out_ << "    color[node] = 2;\n";
  out_ << "  };\n";
  out_ << "  for (const auto& entry : live) {\n";
  out_ << "    if (color[entry.first] == 0) visit(entry.first);\n";
  out_ << "  }\n";
  out_ << "  if (cycle) {\n";
  out_ << "    std::cerr << \"W0005: reference cycle detected among @Share \"\n";
  out_ << "                 \"objects; use @Weak to break it\\n\";\n";
  out_ << "  } else if (!live.empty()) {\n";
  out_ << "    std::cerr << \"W0005: \" << live.size()\n";
  out_ << "              << \" @Share object(s) still alive at shutdown (possible \"\n";
  out_ << "                 \"leak; consider @Weak)\\n\";\n";
  out_ << "  }\n";
  out_ << "}\n";
  out_ << "inline void check(bool condition) {\n";
  out_ << "  if (!condition) {\n";
  out_ << "    std::cerr << \"assertion failed\\n\";\n";
  out_ << "    std::abort();\n";
  out_ << "  }\n";
  out_ << "}\n";
  out_ << "template <class A, class B>\n";
  out_ << "void checkEq(const A& left, const B& right) {\n";
  out_ << "  if (!(left == right)) {\n";
  out_ << "    std::cerr << \"assertion failed: values differ\\n\";\n";
  out_ << "    std::abort();\n";
  out_ << "  }\n";
  out_ << "}\n";
  out_ << "template <class T, class U>\n";
  out_ << "T optionalOrElse(T* pointer, U fallback) {\n";
  out_ << "  return pointer != nullptr ? *pointer : static_cast<T>(fallback);\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "T queuePopFront(std::deque<T>& queue) {\n";
  out_ << "  T value = std::move(queue.front());\n";
  out_ << "  queue.pop_front();\n";
  out_ << "  return value;\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "T queuePopBack(std::deque<T>& queue) {\n";
  out_ << "  T value = std::move(queue.back());\n";
  out_ << "  queue.pop_back();\n";
  out_ << "  return value;\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "struct ArrayView {\n";
  out_ << "  const std::deque<T>* queue = nullptr;\n";
  out_ << "  std::size_t size = 0;\n";
  out_ << "  const T& operator[](std::size_t index) const {\n";
  out_ << "    return (*queue)[index];\n";
  out_ << "  }\n";
  out_ << "};\n";
  out_ << "template <class T>\n";
  out_ << "ArrayView<T> makeArrayView(const std::deque<T>& queue) {\n";
  out_ << "  return ArrayView<T>{&queue, queue.size()};\n";
  out_ << "}\n";
  out_ << "template <class C>\n";
  out_ << "auto checkedIndex(C& container, std::int64_t index, const char* message)\n";
  out_ << "    -> decltype(container[static_cast<std::size_t>(0)]) {\n";
  out_ << "  if (index < 0 || static_cast<std::size_t>(index) >= "
           "container.size()) {\n";
  out_ << "    std::cerr << message << '\\n';\n";
  out_ << "    std::abort();\n";
  out_ << "  }\n";
  out_ << "  return container[static_cast<std::size_t>(index)];\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "const T& checkedIndexView(ArrayView<T> view, std::int64_t index,\n";
  out_ << "                           const char* message) {\n";
  out_ << "  if (index < 0 || static_cast<std::size_t>(index) >= view.size) {\n";
  out_ << "    std::cerr << message << '\\n';\n";
  out_ << "    std::abort();\n";
  out_ << "  }\n";
  out_ << "  return view[static_cast<std::size_t>(index)];\n";
  out_ << "}\n";
  out_ << "template <class C>\n";
  out_ << "auto arrayGet(C& container, std::int64_t index)\n";
  out_ << "    -> decltype(&container[0]) {\n";
  out_ << "  if (index < 0 ||\n";
  out_ << "      static_cast<std::size_t>(index) >= container.size()) {\n";
  out_ << "    return nullptr;\n";
  out_ << "  }\n";
  out_ << "  return &container[static_cast<std::size_t>(index)];\n";
  out_ << "}\n";
  out_ << "template <class T>\n";
  out_ << "const T* arrayViewGet(const ArrayView<T>& view, std::int64_t index) {\n";
  out_ << "  if (index < 0 ||\n";
  out_ << "      static_cast<std::size_t>(index) >= view.size) {\n";
  out_ << "    return nullptr;\n";
  out_ << "  }\n";
  out_ << "  return &view[static_cast<std::size_t>(index)];\n";
  out_ << "}\n";
  out_ << "template <class Map, class Key>\n";
  out_ << "auto mapFind(Map& map, const Key& key)\n";
  out_ << "    -> decltype(&map.begin()->second) {\n";
  out_ << "  auto it = map.find(key);\n";
  out_ << "  return it == map.end() ? nullptr : &it->second;\n";
  out_ << "}\n";
  out_ << R"COORD(
constexpr std::int64_t fixIPow(std::int64_t base, std::int64_t exponent) {
  std::int64_t result = 1;
  for (std::int64_t i = 0; i < exponent; ++i) result *= base;
  return result;
}
constexpr std::int64_t fixMax(std::int64_t a, std::int64_t b) {
  return a > b ? a : b;
}
constexpr int fixNextLength(int bits) {
  if (bits <= 8) return 8;
  if (bits <= 16) return 16;
  if (bits <= 32) return 32;
  if (bits <= 64) return 64;
  return 128;
}
constexpr int fixAddLength(int left, int right) {
  // Widths below 128 keep their historical result width; only a 128-bit
  // operand widens the result to 128.
  if (left > 64 || right > 64) return 128;
  return fixNextLength(static_cast<int>(fixMax(left, right)) + 1);
}
constexpr int fixMulLength(int left, int right) {
  if (left > 64 || right > 64) return 128;
  return fixNextLength(left + right);
}
[[noreturn]] inline void fixOverflow() {
  std::cerr << "fix overflow\n";
  std::abort();
}
[[noreturn]] inline void fixDomain() {
  std::cerr << "fix domain error\n";
  std::abort();
}
inline std::uint64_t fixAbsU(std::int64_t value) {
  return value < 0 ? static_cast<std::uint64_t>(-(value + 1)) + 1
                   : static_cast<std::uint64_t>(value);
}
inline std::int64_t fixAddChecked(std::int64_t a, std::int64_t b) {
  if ((b > 0 && a > std::numeric_limits<std::int64_t>::max() - b) ||
      (b < 0 && a < std::numeric_limits<std::int64_t>::min() - b)) {
    fixOverflow();
  }
  return a + b;
}
inline std::int64_t fixSubChecked(std::int64_t a, std::int64_t b) {
  if ((b < 0 && a > std::numeric_limits<std::int64_t>::max() + b) ||
      (b > 0 && a < std::numeric_limits<std::int64_t>::min() + b)) {
    fixOverflow();
  }
  return a - b;
}
inline std::int64_t fixNegChecked(std::int64_t value) {
  if (value == std::numeric_limits<std::int64_t>::min()) fixOverflow();
  return -value;
}
inline std::int64_t fixMulChecked(std::int64_t a, std::int64_t b) {
  if (a == 0 || b == 0) return 0;
  const bool negative = (a < 0) != (b < 0);
  const std::uint64_t am = fixAbsU(a);
  const std::uint64_t bm = fixAbsU(b);
  const std::uint64_t limit =
      negative ? static_cast<std::uint64_t>(
                     std::numeric_limits<std::int64_t>::max()) + 1
               : static_cast<std::uint64_t>(
                     std::numeric_limits<std::int64_t>::max());
  if (am > limit / bm) fixOverflow();
  const std::uint64_t product = am * bm;
  if (negative) {
    return product ==
                   static_cast<std::uint64_t>(
                       std::numeric_limits<std::int64_t>::max()) + 1
               ? std::numeric_limits<std::int64_t>::min()
               : -static_cast<std::int64_t>(product);
  }
  return static_cast<std::int64_t>(product);
}
inline std::int64_t fixMulWideRounded(std::int64_t a, std::int64_t b,
                                      std::int64_t divisor) {
  if (divisor == 0) fixOverflow();
  const bool negative = ((a < 0) != (b < 0)) != (divisor < 0);
  const long double approximate =
      static_cast<long double>(a) * static_cast<long double>(b) /
      static_cast<long double>(divisor);
  if (!std::isfinite(static_cast<double>(approximate)) ||
      approximate > 9223372036854775807.0L ||
      approximate < -9223372036854775808.0L) {
    fixOverflow();
  }
#if defined(__SIZEOF_INT128__)
  __int128 product = static_cast<__int128>(a) * static_cast<__int128>(b);
  __int128 quotient = product / divisor;
  const __int128 remainder = product % divisor;
  if (remainder != 0) {
    const __int128 twice =
        remainder < 0 ? -remainder * 2 : remainder * 2;
    const __int128 absDivisor =
        divisor < 0 ? -static_cast<__int128>(divisor) : divisor;
    if (twice >= absDivisor) {
      if (negative) {
        --quotient;
      } else {
        ++quotient;
      }
    }
  }
  if (quotient > std::numeric_limits<std::int64_t>::max() ||
      quotient < std::numeric_limits<std::int64_t>::min()) {
    fixOverflow();
  }
  return static_cast<std::int64_t>(quotient);
#elif defined(_MSC_VER) && (defined(_M_X64) || defined(_M_ARM64))
  std::int64_t high = 0;
  const std::int64_t low = _mul128(a, b, &high);
  std::int64_t remainder = 0;
  std::int64_t quotient = _div128(high, low, divisor, &remainder);
  if (remainder != 0) {
    const std::uint64_t magnitude = fixAbsU(remainder);
    const std::uint64_t absDivisor = fixAbsU(divisor);
    if (magnitude >= absDivisor - magnitude) {
      quotient += negative ? -1 : 1;
    }
  }
  return quotient;
#else
  const long double scaled =
      static_cast<long double>(a) * static_cast<long double>(b) /
      static_cast<long double>(divisor);
  if (!std::isfinite(static_cast<double>(scaled)) ||
      scaled > 9223372036854775807.0L ||
      scaled < -9223372036854775808.0L) {
    fixOverflow();
  }
  return static_cast<std::int64_t>(std::llroundl(scaled));
#endif
}
inline std::int64_t fixTruncDiv(std::int64_t value, std::int64_t divisor) {
  if (divisor == 0) fixOverflow();
  const bool negative = (value < 0) != (divisor < 0);
  const std::uint64_t magnitude = fixAbsU(value);
  const std::uint64_t denominator = fixAbsU(divisor);
  const std::uint64_t quotient = magnitude / denominator;
  if (negative) {
    return quotient ==
                   static_cast<std::uint64_t>(
                       std::numeric_limits<std::int64_t>::max()) + 1
               ? std::numeric_limits<std::int64_t>::min()
               : -static_cast<std::int64_t>(quotient);
  }
  if (quotient >
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    fixOverflow();
  }
  return static_cast<std::int64_t>(quotient);
}
inline std::int64_t fixRoundDiv(std::int64_t value, std::int64_t divisor) {
  if (divisor == 0) fixOverflow();
  const bool negative = (value < 0) != (divisor < 0);
  const std::uint64_t magnitude = fixAbsU(value);
  const std::uint64_t denominator = fixAbsU(divisor);
  std::uint64_t quotient = magnitude / denominator;
  const std::uint64_t remainder = magnitude % denominator;
  if (remainder != 0 && remainder >= denominator - remainder) ++quotient;
  if (negative) {
    return quotient ==
                   static_cast<std::uint64_t>(
                       std::numeric_limits<std::int64_t>::max()) + 1
               ? std::numeric_limits<std::int64_t>::min()
               : -static_cast<std::int64_t>(quotient);
  }
  if (quotient >
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    fixOverflow();
  }
  return static_cast<std::int64_t>(quotient);
}
inline long double fixScaleLD(std::int64_t radix, std::int64_t power) {
  long double result = 1.0L;
  const std::int64_t magnitude = power < 0 ? -power : power;
  for (std::int64_t i = 0; i < magnitude; ++i) {
    result *= static_cast<long double>(radix);
  }
  return power < 0 ? 1.0L / result : result;
}
inline std::int64_t fixRescaleRaw(std::int64_t raw, std::int64_t fromPower,
                                  std::int64_t toPower,
                                  std::int64_t radix) {
  if (fromPower == toPower) return raw;
  const std::int64_t delta = toPower - fromPower;
  if (delta > 0) {
    std::int64_t factor = 1;
    bool exact = true;
    for (std::int64_t i = 0; i < delta; ++i) {
      if (factor >
          std::numeric_limits<std::int64_t>::max() / radix) {
        exact = false;
        break;
      }
      factor *= radix;
    }
    if (exact &&
        (raw == 0 ||
         (raw > 0
              ? raw <= std::numeric_limits<std::int64_t>::max() / factor
              : raw >= std::numeric_limits<std::int64_t>::min() / factor))) {
      return raw * factor;
    }
  } else {
    std::int64_t factor = 1;
    bool exact = true;
    for (std::int64_t i = 0; i < -delta; ++i) {
      if (factor >
          std::numeric_limits<std::int64_t>::max() / radix) {
        exact = false;
        break;
      }
      factor *= radix;
    }
    if (exact) return fixRoundDiv(raw, factor);
  }
  const long double scaled =
      static_cast<long double>(raw) * fixScaleLD(radix, delta);
  if (!std::isfinite(static_cast<double>(scaled)) ||
      scaled > 9223372036854775807.0L ||
      scaled < -9223372036854775808.0L) {
    fixOverflow();
  }
  return static_cast<std::int64_t>(std::llroundl(scaled));
}
inline std::int64_t fixConvertRaw(std::int64_t raw, std::int64_t fromPower,
                                  std::int64_t fromRadix, std::int64_t toPower,
                                  std::int64_t toRadix) {
  std::int64_t value = 0;
  if (fromRadix == toRadix) {
    value = fixRescaleRaw(raw, fromPower, toPower, fromRadix);
  } else {
    const long double scaled = static_cast<long double>(raw) *
                               fixScaleLD(toRadix, toPower) /
                               fixScaleLD(fromRadix, fromPower);
    if (!std::isfinite(static_cast<double>(scaled)) ||
        scaled > 9223372036854775807.0L ||
        scaled < -9223372036854775808.0L) {
      fixOverflow();
    }
    value = static_cast<std::int64_t>(std::llroundl(scaled));
  }
  return value;
}
inline std::int64_t fixDivideRaw(std::int64_t a, std::int64_t b,
                                 std::int64_t powerA, std::int64_t powerB,
                                 std::int64_t targetPower,
                                 std::int64_t radix) {
  if (b == 0) {
    std::cerr << "fix division by zero\n";
    std::abort();
  }
  const std::int64_t delta = powerB + targetPower - powerA;
  if (delta >= 0) {
    std::int64_t factor = 1;
    bool exact = true;
    for (std::int64_t i = 0; i < delta; ++i) {
      if (factor >
          std::numeric_limits<std::int64_t>::max() / radix) {
        exact = false;
        break;
      }
      factor *= radix;
    }
    if (exact &&
        (a == 0 ||
         (a > 0
              ? a <= std::numeric_limits<std::int64_t>::max() / factor
              : a >= std::numeric_limits<std::int64_t>::min() / factor))) {
      return fixRoundDiv(a * factor, b);
    }
  } else {
    std::int64_t factor = 1;
    bool exact = true;
    for (std::int64_t i = 0; i < -delta; ++i) {
      if (factor >
          std::numeric_limits<std::int64_t>::max() / radix) {
        exact = false;
        break;
      }
      factor *= radix;
    }
    if (exact &&
        (b == 0 ||
         (b > 0
              ? b <= std::numeric_limits<std::int64_t>::max() / factor
              : b >= std::numeric_limits<std::int64_t>::min() / factor))) {
      return fixRoundDiv(a, b * factor);
    }
  }
  const long double scaled =
      static_cast<long double>(a) * fixScaleLD(radix, delta) /
      static_cast<long double>(b);
  if (!std::isfinite(static_cast<double>(scaled)) ||
      scaled > 9223372036854775807.0L ||
      scaled < -9223372036854775808.0L) {
    fixOverflow();
  }
  return static_cast<std::int64_t>(std::llroundl(scaled));
}
inline std::uint64_t fixMaskFor(int length) {
  return length >= 64 ? ~static_cast<std::uint64_t>(0)
                      : (static_cast<std::uint64_t>(1) << length) - 1;
}
inline std::string fixBaseDigits(std::uint64_t value, std::uint64_t base) {
  if (value == 0) return "0";
  const char* alphabet = "0123456789abcdefghijklmnopqrstuvwxyz";
  std::string digits;
  while (value != 0) {
    digits.push_back(alphabet[value % base]);
    value /= base;
  }
  std::reverse(digits.begin(), digits.end());
  return digits;
}
inline std::uint64_t fixToBits(std::int64_t value, int length) {
  return static_cast<std::uint64_t>(value) & fixMaskFor(length);
}
inline std::int64_t fixFromBits(std::uint64_t bits, int length) {
  if (length < 64) {
    const std::uint64_t mask = fixMaskFor(length);
    const std::uint64_t sign = static_cast<std::uint64_t>(1) << (length - 1);
    bits &= mask;
    if ((bits & sign) != 0) bits |= ~mask;
  }
  return static_cast<std::int64_t>(bits);
}
constexpr std::int64_t fixIncrementRaw(std::int64_t power,
                                       std::int64_t radix) {
  if (power >= 0) return fixIPow(radix, power);
  const long double scaled =
      1.0L / static_cast<long double>(fixIPow(radix, -power));
  const long double rounded = scaled >= 0.0L ? scaled + 0.5L : scaled - 0.5L;
  return static_cast<std::int64_t>(rounded);
}
// ---------------------------------------------------------------------------
// @Length(128) raw layer.
//
// The raw of Fix<..., 128> is coord_rt::UInt128 used as a signed
// two's-complement 128-bit integer. Products and quotients that can exceed 128
// bits go through a portable 256-bit intermediate (four 64-bit limbs), so a
// 128x128 multiply or divide is never silently truncated. The type itself is a
// custom two-limb integer: no non-standard library is required. GCC/Clang use
// __int128 and 64-bit MSVC uses _mul128 for the 64x64->128 primitive, with a
// portable 32-bit split fallback for every other compiler/target.
// ---------------------------------------------------------------------------
inline UInt128 fixWideFromI64(std::int64_t value) {
  UInt128 result;
  result.lo = static_cast<std::uint64_t>(value);
  result.hi = value < 0 ? ~static_cast<std::uint64_t>(0) : 0;
  return result;
}
/// Widens a raw value into 128-bit space (sign-extending narrow raws).
inline UInt128 fixRawToU128(std::int64_t value) {
  return fixWideFromI64(value);
}
inline UInt128 fixRawToU128(UInt128 value) {
  return value;
}
/// Converts a raw value to an explicitly chosen wide type: identity for a
/// 64-bit result type, sign extension for a 128-bit result type.
template <class W>
struct FixRawCast;

template <>
struct FixRawCast<std::int64_t> {
  static std::int64_t to(std::int64_t value) { return value; }
  static std::int64_t to(UInt128 value) {
    return static_cast<std::int64_t>(value.lo);
  }
};

template <>
struct FixRawCast<UInt128> {
  static UInt128 to(std::int64_t value) { return fixWideFromI64(value); }
  static UInt128 to(UInt128 value) { return value; }
};
inline bool fixWideZero(UInt128 value) {
  return value.hi == 0 && value.lo == 0;
}
inline bool fixWideNegative(UInt128 value) {
  return (value.hi >> 63) != 0;
}
inline UInt128 fixWideNegate(UInt128 value) {
  UInt128 result;
  result.lo = ~value.lo + 1;
  result.hi = ~value.hi + (result.lo == 0 ? 1ULL : 0ULL);
  return result;
}
inline UInt128 fixWideAbs(UInt128 value) {
  return fixWideNegative(value) ? fixWideNegate(value) : value;
}
inline bool fixWideEqual(UInt128 left, UInt128 right) {
  return left.hi == right.hi && left.lo == right.lo;
}
inline int fixWideCompare(UInt128 left, UInt128 right) {
  const bool leftNegative = fixWideNegative(left);
  const bool rightNegative = fixWideNegative(right);
  if (leftNegative != rightNegative) {
    return leftNegative ? -1 : 1;
  }
  if (left.hi != right.hi) return left.hi < right.hi ? -1 : 1;
  if (left.lo != right.lo) return left.lo < right.lo ? -1 : 1;
  return 0;
}
inline bool fixRawLess(std::int64_t left, std::int64_t right) {
  return left < right;
}
inline bool fixRawLess(UInt128 left, UInt128 right) {
  return fixWideCompare(left, right) < 0;
}
inline bool fixRawEqual(std::int64_t left, std::int64_t right) {
  return left == right;
}
inline bool fixRawEqual(UInt128 left, UInt128 right) {
  return fixWideEqual(left, right);
}
inline std::int64_t fixRawRemainder(std::int64_t dividend,
                                    std::int64_t divisor) {
  return dividend % divisor;
}
inline UInt128 fixRawRemainder(UInt128 dividend, UInt128 divisor) {
  const bool negative = fixWideNegative(dividend);
  const UInt128 remainder =
      fixWideAbs(dividend) % fixWideAbs(divisor);
  return negative && !fixWideZero(remainder) ? fixWideNegate(remainder)
                                             : remainder;
}
inline UInt128 fixWideNot(UInt128 value) {
  UInt128 result;
  result.lo = ~value.lo;
  result.hi = ~value.hi;
  return result;
}
inline UInt128 fixWideAnd(UInt128 left, UInt128 right) {
  UInt128 result;
  result.lo = left.lo & right.lo;
  result.hi = left.hi & right.hi;
  return result;
}
inline UInt128 fixWideOr(UInt128 left, UInt128 right) {
  UInt128 result;
  result.lo = left.lo | right.lo;
  result.hi = left.hi | right.hi;
  return result;
}
inline UInt128 fixWideXor(UInt128 left, UInt128 right) {
  UInt128 result;
  result.lo = left.lo ^ right.lo;
  result.hi = left.hi ^ right.hi;
  return result;
}
inline UInt128 fixWideShl(UInt128 value, int amount) {
  if (amount <= 0) return value;
  if (amount >= 128) return UInt128(0);
  return value << amount;
}
inline UInt128 fixWideShrArith(UInt128 value, int amount) {
  if (amount <= 0) return value;
  if (amount >= 128) {
    return fixWideNegative(value) ? fixWideFromI64(-1) : UInt128(0);
  }
  UInt128 result = value >> amount;
  if (fixWideNegative(value)) {
    UInt128 fill;
    fill.lo = ~static_cast<std::uint64_t>(0);
    fill.hi = ~static_cast<std::uint64_t>(0);
    fill = fill << (128 - amount);
    result.lo |= fill.lo;
    result.hi |= fill.hi;
  }
  return result;
}
inline std::int64_t fixWideToI64(UInt128 value) {
  if (fixWideNegative(value)) {
    if (value.hi != ~static_cast<std::uint64_t>(0) ||
        value.lo < (static_cast<std::uint64_t>(1) << 63)) {
      fixOverflow();
    }
    return static_cast<std::int64_t>(value.lo);
  }
  if (value.hi != 0 ||
      value.lo > static_cast<std::uint64_t>(
                     std::numeric_limits<std::int64_t>::max())) {
    fixOverflow();
  }
  return static_cast<std::int64_t>(value.lo);
}
inline long double fixWideToLongDouble(UInt128 value) {
  const bool negative = fixWideNegative(value);
  const UInt128 magnitude = negative ? fixWideNegate(value) : value;
  const long double twoTo64 = 18446744073709551616.0L;
  const long double result = static_cast<long double>(magnitude.hi) * twoTo64 +
                             static_cast<long double>(magnitude.lo);
  return negative ? -result : result;
}
inline UInt128 fixWideFromLongDouble(long double value) {
  const long double limit = 170141183460469231731687303715884105728.0L;
  if (!std::isfinite(static_cast<double>(value)) || value >= limit ||
      value < -limit) {
    fixOverflow();
  }
  const bool negative = value < 0.0L;
  const long double magnitude = negative ? -value : value;
  long double rounded = std::floor(magnitude);
  if (magnitude - rounded >= 0.5L) {
    rounded += 1.0L;
  }
  if (negative) {
    if (rounded > limit) fixOverflow();
  } else if (rounded >= limit) {
    fixOverflow();
  }
  const long double twoTo64 = 18446744073709551616.0L;
  const long double highValue = std::floor(rounded / twoTo64);
  const long double lowValue = rounded - highValue * twoTo64;
  UInt128 result;
  result.hi = static_cast<std::uint64_t>(highValue);
  result.lo = static_cast<std::uint64_t>(lowValue);
  if (negative) result = fixWideNegate(result);
  return result;
}
inline UInt128 fixWidePositiveLimit() {
  UInt128 limit;
  limit.lo = ~static_cast<std::uint64_t>(0);
  limit.hi = 0x7fffffffffffffffULL;
  return limit;
}
inline UInt128 fixWideNegativeLimit() {
  UInt128 limit;
  limit.lo = 0;
  limit.hi = 0x8000000000000000ULL;
  return limit;
}
inline std::uint64_t fixMul64(std::uint64_t left, std::uint64_t right,
                              std::uint64_t& high) {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_ARM64))
  return _umul128(left, right, &high);
#elif defined(__SIZEOF_INT128__)
  const unsigned __int128 product =
      static_cast<unsigned __int128>(left) * right;
  high = static_cast<std::uint64_t>(product >> 64);
  return static_cast<std::uint64_t>(product);
#else
  const std::uint64_t leftLow = left & 0xffffffffULL;
  const std::uint64_t leftHigh = left >> 32;
  const std::uint64_t rightLow = right & 0xffffffffULL;
  const std::uint64_t rightHigh = right >> 32;
  const std::uint64_t lowLow = leftLow * rightLow;
  const std::uint64_t lowHigh = leftLow * rightHigh;
  const std::uint64_t highLow = leftHigh * rightLow;
  const std::uint64_t highHigh = leftHigh * rightHigh;
  const std::uint64_t middle = (lowLow >> 32) + (lowHigh & 0xffffffffULL) +
                               (highLow & 0xffffffffULL);
  high = highHigh + (lowHigh >> 32) + (highLow >> 32) + (middle >> 32);
  return (lowLow & 0xffffffffULL) | (middle << 32);
#endif
}
struct FixU256 {
  std::uint64_t words[4] = {0, 0, 0, 0};
};
inline FixU256 makeFixU256(std::uint64_t value) {
  FixU256 result;
  result.words[0] = value;
  return result;
}
inline FixU256 fixU256FromU128(UInt128 value) {
  FixU256 result;
  result.words[0] = value.lo;
  result.words[1] = value.hi;
  return result;
}
inline bool fixU256Zero(const FixU256& value) {
  return value.words[0] == 0 && value.words[1] == 0 &&
         value.words[2] == 0 && value.words[3] == 0;
}
inline int fixU256Compare(const FixU256& left, const FixU256& right) {
  for (int index = 3; index >= 0; --index) {
    if (left.words[index] != right.words[index]) {
      return left.words[index] < right.words[index] ? -1 : 1;
    }
  }
  return 0;
}
inline FixU256 fixU256Sub(const FixU256& left, const FixU256& right) {
  FixU256 result;
  std::uint64_t borrow = 0;
  for (int index = 0; index < 4; ++index) {
    const std::uint64_t difference = left.words[index] - right.words[index];
    const std::uint64_t nextBorrow =
        left.words[index] < right.words[index] ? std::uint64_t{1}
                                               : std::uint64_t{0};
    result.words[index] = difference - borrow;
    borrow = difference < borrow ? 1 : nextBorrow;
  }
  return result;
}
inline FixU256 fixU256Shl1(const FixU256& value) {
  FixU256 result;
  result.words[0] = value.words[0] << 1;
  result.words[1] = (value.words[1] << 1) | (value.words[0] >> 63);
  result.words[2] = (value.words[2] << 1) | (value.words[1] >> 63);
  result.words[3] = (value.words[3] << 1) | (value.words[2] >> 63);
  return result;
}
inline bool fixU256Bit(const FixU256& value, int index) {
  if (index < 0 || index >= 256) return false;
  return ((value.words[index / 64] >> (index % 64)) & 1ULL) != 0;
}
inline void fixU256SetBit(FixU256& value, int index) {
  if (index < 0 || index >= 256) return;
  value.words[index / 64] |= (static_cast<std::uint64_t>(1) << (index % 64));
}
inline bool fixU256FitsU128(const FixU256& value, UInt128& out) {
  if (value.words[2] != 0 || value.words[3] != 0) return false;
  out.hi = value.words[1];
  out.lo = value.words[0];
  return true;
}
inline FixU256 fixU256AddOne(const FixU256& value, bool& overflow) {
  FixU256 result = value;
  for (int index = 0; index < 4; ++index) {
    ++result.words[index];
    if (result.words[index] != 0) return result;
  }
  overflow = true;
  return result;
}
inline FixU256 fixU256MulU64(const FixU256& value, std::uint64_t factor,
                             bool& overflow) {
  FixU256 result;
  std::uint64_t carry = 0;
  for (int index = 0; index < 4; ++index) {
    std::uint64_t productHigh = 0;
    const std::uint64_t productLow =
        fixMul64(value.words[index], factor, productHigh);
    std::uint64_t sum = productLow + carry;
    if (sum < productLow) ++productHigh;
    result.words[index] = sum;
    carry = productHigh;
  }
  if (carry != 0) overflow = true;
  return result;
}
inline FixU256 fixU256MulU128(UInt128 left, UInt128 right) {
  std::uint64_t high00 = 0;
  const std::uint64_t low00 = fixMul64(left.lo, right.lo, high00);
  std::uint64_t high01 = 0;
  const std::uint64_t low01 = fixMul64(left.lo, right.hi, high01);
  std::uint64_t high10 = 0;
  const std::uint64_t low10 = fixMul64(left.hi, right.lo, high10);
  std::uint64_t high11 = 0;
  const std::uint64_t low11 = fixMul64(left.hi, right.hi, high11);
  FixU256 result;
  result.words[0] = low00;
  std::uint64_t middle = high00 + low01;
  std::uint64_t carry = middle < high00 ? 1 : 0;
  const std::uint64_t middlePlus = middle + low10;
  carry += middlePlus < middle ? 1 : 0;
  result.words[1] = middlePlus;
  std::uint64_t upper = high01 + high10;
  std::uint64_t upperCarry = upper < high01 ? 1 : 0;
  const std::uint64_t upperPlus = upper + low11;
  upperCarry += upperPlus < upper ? 1 : 0;
  const std::uint64_t upperCarryPlus = upperPlus + carry;
  upperCarry += upperCarryPlus < upperPlus ? 1 : 0;
  result.words[2] = upperCarryPlus;
  result.words[3] = high11 + upperCarry;
  return result;
}
inline void fixU256DivMod(const FixU256& numerator, const FixU256& divisor,
                          FixU256& quotient, FixU256& remainder) {
  quotient = FixU256{};
  remainder = FixU256{};
  if (fixU256Zero(divisor)) return;
  if ((divisor.words[3] >> 63) != 0) {
    if (fixU256Compare(numerator, divisor) >= 0) {
      quotient = makeFixU256(1);
      remainder = fixU256Sub(numerator, divisor);
    } else {
      remainder = numerator;
    }
    return;
  }
  for (int bit = 255; bit >= 0; --bit) {
    remainder = fixU256Shl1(remainder);
    if (fixU256Bit(numerator, bit)) fixU256SetBit(remainder, 0);
    if (fixU256Compare(remainder, divisor) >= 0) {
      remainder = fixU256Sub(remainder, divisor);
      fixU256SetBit(quotient, bit);
    }
  }
}
/// radix^exponent as a 256-bit factor; `tooLarge` marks a factor beyond 2^256.
struct FixFactor {
  FixU256 value;
  bool tooLarge = false;
};
inline FixFactor fixPowFactor(std::int64_t radix, std::int64_t exponent) {
  FixFactor factor;
  factor.value = makeFixU256(1);
  const std::uint64_t base = static_cast<std::uint64_t>(radix);
  for (std::int64_t index = 0; index < exponent; ++index) {
    bool overflow = false;
    factor.value = fixU256MulU64(factor.value, base, overflow);
    if (overflow) {
      factor.tooLarge = true;
      return factor;
    }
  }
  return factor;
}
/// Quotient of a 256-bit numerator by a factor, rounded half away from zero,
/// with the signed 128-bit range checked. A factor beyond 2^256 makes the
/// quotient zero for every numerator produced by the fix arithmetic.
inline UInt128 fixWideDivideRounded(FixU256 numerator, const FixFactor& divisor,
                                    bool negative) {
  if (divisor.tooLarge) return UInt128(0);
  FixU256 quotient;
  FixU256 remainder;
  fixU256DivMod(numerator, divisor.value, quotient, remainder);
  if (!fixU256Zero(remainder)) {
    bool roundUp = false;
    if (fixU256Bit(remainder, 255)) {
      roundUp = true;
    } else {
      roundUp = fixU256Compare(fixU256Shl1(remainder), divisor.value) >= 0;
    }
    if (roundUp) {
      bool overflow = false;
      quotient = fixU256AddOne(quotient, overflow);
      if (overflow) fixOverflow();
    }
  }
  const UInt128 limit =
      negative ? fixWideNegativeLimit() : fixWidePositiveLimit();
  if (fixU256Compare(quotient, fixU256FromU128(limit)) > 0) fixOverflow();
  UInt128 magnitude;
  if (!fixU256FitsU128(quotient, magnitude)) fixOverflow();
  return negative && !fixWideZero(magnitude) ? fixWideNegate(magnitude)
                                             : magnitude;
}
/// Full 256x256 -> 256 multiply. The caller falls back to the shape-rounded
/// path when the exact raw power no longer fits 256 bits.
inline FixU256 fixU256MulFull(const FixU256& left, const FixU256& right,
                              bool& overflow) {
  std::uint64_t product[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  for (int i = 0; i < 4; ++i) {
    std::uint64_t carry = 0;
    for (int j = 0; j < 4; ++j) {
      std::uint64_t high = 0;
      const std::uint64_t low = fixMul64(left.words[i], right.words[j], high);
      const std::uint64_t sum = product[i + j] + low;
      std::uint64_t extra = sum < low ? 1 : 0;
      const std::uint64_t sumWithCarry = sum + carry;
      extra += sumWithCarry < carry ? 1 : 0;
      product[i + j] = sumWithCarry;
      if (extra != 0 &&
          high > std::numeric_limits<std::uint64_t>::max() - extra) {
        overflow = true;
      }
      carry = high + extra;
    }
    int index = i + 4;
    while (carry != 0 && index < 8) {
      const std::uint64_t sum = product[index] + carry;
      carry = sum < carry ? 1 : 0;
      product[index] = sum;
      ++index;
    }
    if (carry != 0) overflow = true;
  }
  FixU256 result;
  for (int i = 0; i < 4; ++i) result.words[i] = product[i];
  for (int i = 4; i < 8; ++i) {
    if (product[i] != 0) overflow = true;
  }
  return result;
}
inline FixU256 fixU256Pow(FixU256 base, std::uint64_t exponent,
                          bool& overflow) {
  FixU256 result = makeFixU256(1);
  while (exponent != 0) {
    if ((exponent & 1U) != 0) {
      result = fixU256MulFull(result, base, overflow);
      if (overflow) return result;
    }
    exponent >>= 1U;
    if (exponent != 0) {
      base = fixU256MulFull(base, base, overflow);
      if (overflow) return base;
    }
  }
  return result;
}
/// Exact raw^n for a positive integer exponent: the pow is computed by
/// squaring on the full 256-bit raw magnitude and the single rescale to the
/// target power is rounded half away from zero. Returns false when the exact
/// intermediate does not fit 256 bits, in which case the caller uses the
/// shape-by-shape squaring fallback.
inline bool fixExactPositivePower(UInt128 magnitude, std::uint64_t exponent,
                                  std::int64_t power, std::int64_t radix,
                                  bool negative, UInt128& out) {
  bool overflow = false;
  const FixU256 rawPower =
      fixU256Pow(fixU256FromU128(magnitude), exponent, overflow);
  if (overflow) return false;
  if (power >= 0) {
    FixFactor divisor;
    divisor.value = makeFixU256(1);
    if (power > 0) {
      const std::uint64_t factorExponent = exponent - 1;
      if (factorExponent >
          static_cast<std::uint64_t>(
              std::numeric_limits<std::int64_t>::max() / power)) {
        divisor.tooLarge = true;
      } else {
        divisor = fixPowFactor(radix, power * static_cast<std::int64_t>(
                                                 factorExponent));
      }
    }
    out = fixWideDivideRounded(rawPower, divisor, negative);
    return true;
  }
  const std::int64_t absPower = -power;
  const std::uint64_t factorExponent = exponent - 1;
  if (factorExponent > static_cast<std::uint64_t>(
                           std::numeric_limits<std::int64_t>::max() /
                           absPower)) {
    return false;
  }
  FixFactor factor =
      fixPowFactor(radix, absPower * static_cast<std::int64_t>(factorExponent));
  if (factor.tooLarge) return false;
  const FixU256 product = fixU256MulFull(rawPower, factor.value, overflow);
  if (overflow) return false;
  FixFactor one;
  one.value = makeFixU256(1);
  out = fixWideDivideRounded(product, one, negative);
  return true;
}
inline UInt128 fixWideTruncDivRaw(UInt128 value, UInt128 divisor) {
  if (fixWideZero(divisor)) fixOverflow();
  if (fixWideZero(value)) return UInt128(0);
  const bool negative = fixWideNegative(value) != fixWideNegative(divisor);
  const UInt128 quotient = fixWideAbs(value) / fixWideAbs(divisor);
  const UInt128 limit =
      negative ? fixWideNegativeLimit() : fixWidePositiveLimit();
  if (fixWideCompare(quotient, limit) > 0) fixOverflow();
  return negative && !fixWideZero(quotient) ? fixWideNegate(quotient)
                                            : quotient;
}
inline UInt128 fixWideRoundDivRaw(UInt128 value, UInt128 divisor) {
  if (fixWideZero(divisor)) fixOverflow();
  if (fixWideZero(value)) return UInt128(0);
  const bool negative = fixWideNegative(value) != fixWideNegative(divisor);
  const UInt128 numerator = fixWideAbs(value);
  const UInt128 denominator = fixWideAbs(divisor);
  UInt128 quotient = numerator / denominator;
  const UInt128 remainder = numerator % denominator;
  if (!fixWideZero(remainder) && !(remainder < denominator - remainder)) {
    quotient = quotient + UInt128(1);
  }
  const UInt128 limit =
      negative ? fixWideNegativeLimit() : fixWidePositiveLimit();
  if (fixWideCompare(quotient, limit) > 0) fixOverflow();
  return negative && !fixWideZero(quotient) ? fixWideNegate(quotient)
                                            : quotient;
}
inline UInt128 fixAddChecked(UInt128 a, UInt128 b) {
  const UInt128 sum = a + b;
  if (((a.hi ^ sum.hi) & (b.hi ^ sum.hi) & 0x8000000000000000ULL) != 0) {
    fixOverflow();
  }
  return sum;
}
inline UInt128 fixSubChecked(UInt128 a, UInt128 b) {
  const UInt128 difference = a - b;
  if (((a.hi ^ b.hi) & (a.hi ^ difference.hi) &
       0x8000000000000000ULL) != 0) {
    fixOverflow();
  }
  return difference;
}
inline UInt128 fixNegChecked(UInt128 value) {
  if (value.hi == 0x8000000000000000ULL && value.lo == 0) fixOverflow();
  return fixWideNegate(value);
}
inline UInt128 fixMulChecked(UInt128 a, UInt128 b) {
  if (fixWideZero(a) || fixWideZero(b)) return UInt128(0);
  const bool negative = fixWideNegative(a) != fixWideNegative(b);
  const UInt128 left = fixWideAbs(a);
  const UInt128 right = fixWideAbs(b);
  const UInt128 limit =
      negative ? fixWideNegativeLimit() : fixWidePositiveLimit();
  if (fixWideCompare(left, limit) > 0) fixOverflow();
  const UInt128 threshold = limit / left;
  if (threshold < right) fixOverflow();
  const UInt128 product = left * right;
  return negative ? fixWideNegate(product) : product;
}
inline UInt128 fixMulWideRounded(UInt128 a, UInt128 b,
                                 const FixFactor& divisor) {
  if (fixWideZero(a) || fixWideZero(b)) return UInt128(0);
  const bool negative = fixWideNegative(a) != fixWideNegative(b);
  const FixU256 product = fixU256MulU128(fixWideAbs(a), fixWideAbs(b));
  return fixWideDivideRounded(product, divisor, negative);
}
inline UInt128 fixRescaleRaw(UInt128 raw, std::int64_t fromPower,
                             std::int64_t toPower, std::int64_t radix) {
  if (fromPower == toPower) return raw;
  if (fixWideZero(raw)) return raw;
  const std::int64_t delta = toPower - fromPower;
  const bool negative = fixWideNegative(raw);
  const UInt128 magnitude = fixWideAbs(raw);
  if (delta > 0) {
    const FixFactor factor = fixPowFactor(radix, delta);
    if (factor.tooLarge) fixOverflow();
    UInt128 factorValue;
    if (!fixU256FitsU128(factor.value, factorValue)) fixOverflow();
    const UInt128 limit =
        negative ? fixWideNegativeLimit() : fixWidePositiveLimit();
    if (fixWideCompare(factorValue, limit) > 0) fixOverflow();
    const FixU256 product = fixU256MulU128(magnitude, factorValue);
    if (fixU256Compare(product, fixU256FromU128(limit)) > 0) fixOverflow();
    UInt128 result;
    if (!fixU256FitsU128(product, result)) fixOverflow();
    return negative ? fixWideNegate(result) : result;
  }
  const FixFactor factor = fixPowFactor(radix, -delta);
  return fixWideDivideRounded(fixU256FromU128(magnitude), factor, negative);
}
inline UInt128 fixConvertRawWide(UInt128 raw, std::int64_t fromPower,
                                 std::int64_t fromRadix,
                                 std::int64_t toPower,
                                 std::int64_t toRadix) {
  if (fromRadix == toRadix) {
    return fixRescaleRaw(raw, fromPower, toPower, fromRadix);
  }
  if (fixWideZero(raw)) return raw;
  const bool negative = fixWideNegative(raw);
  const UInt128 magnitude = fixWideAbs(raw);
  FixU256 numerator = fixU256FromU128(magnitude);
  FixU256 denominator = makeFixU256(1);
  bool denominatorTooLarge = false;
  const auto multiply = [](FixU256& value, std::uint64_t base,
                           std::int64_t count, bool& overflow) {
    for (std::int64_t index = 0; index < count; ++index) {
      value = fixU256MulU64(value, base, overflow);
      if (overflow) return;
    }
  };
  if (fromPower < 0) {
    bool overflow = false;
    multiply(numerator, static_cast<std::uint64_t>(fromRadix), -fromPower,
             overflow);
    if (overflow) fixOverflow();
  } else if (fromPower > 0) {
    bool overflow = false;
    multiply(denominator, static_cast<std::uint64_t>(fromRadix), fromPower,
             overflow);
    denominatorTooLarge = overflow;
  }
  if (!denominatorTooLarge) {
    if (toPower > 0) {
      bool overflow = false;
      multiply(numerator, static_cast<std::uint64_t>(toRadix), toPower,
               overflow);
      if (overflow) fixOverflow();
    } else if (toPower < 0) {
      bool overflow = false;
      multiply(denominator, static_cast<std::uint64_t>(toRadix), -toPower,
               overflow);
      denominatorTooLarge = overflow;
    }
  }
  FixFactor divisor;
  divisor.value = denominator;
  divisor.tooLarge = denominatorTooLarge;
  return fixWideDivideRounded(numerator, divisor, negative);
}
inline UInt128 fixDivideRaw(UInt128 a, UInt128 b, std::int64_t powerA,
                            std::int64_t powerB, std::int64_t targetPower,
                            std::int64_t radix) {
  if (fixWideZero(b)) {
    std::cerr << "fix division by zero\n";
    std::abort();
  }
  if (fixWideZero(a)) return UInt128(0);
  const std::int64_t delta = powerB + targetPower - powerA;
  const bool negative = fixWideNegative(a) != fixWideNegative(b);
  const UInt128 magnitudeA = fixWideAbs(a);
  const UInt128 magnitudeB = fixWideAbs(b);
  FixU256 numerator = fixU256FromU128(magnitudeA);
  FixU256 denominator = fixU256FromU128(magnitudeB);
  if (delta > 0) {
    const FixFactor factor = fixPowFactor(radix, delta);
    if (factor.tooLarge) fixOverflow();
    UInt128 factorValue;
    if (!fixU256FitsU128(factor.value, factorValue)) fixOverflow();
    numerator = fixU256MulU128(magnitudeA, factorValue);
  } else if (delta < 0) {
    const FixFactor factor = fixPowFactor(radix, -delta);
    if (factor.tooLarge) return UInt128(0);
    UInt128 factorValue;
    if (!fixU256FitsU128(factor.value, factorValue)) return UInt128(0);
    denominator = fixU256MulU128(magnitudeB, factorValue);
  }
  FixFactor divisor;
  divisor.value = denominator;
  return fixWideDivideRounded(numerator, divisor, negative);
}
/// Exact a*b*radix^exponent for a target power above the natural product
/// power; only the final 128-bit result is rounded/checked.
inline UInt128 fixWideMulScaleUp(UInt128 a, UInt128 b, std::int64_t radix,
                                 std::int64_t exponent) {
  if (fixWideZero(a) || fixWideZero(b)) return UInt128(0);
  const bool negative = fixWideNegative(a) != fixWideNegative(b);
  const FixU256 product = fixU256MulU128(fixWideAbs(a), fixWideAbs(b));
  const FixFactor factor = fixPowFactor(radix, exponent);
  if (factor.tooLarge) fixOverflow();
  UInt128 factorValue;
  if (!fixU256FitsU128(factor.value, factorValue)) fixOverflow();
  const UInt128 limit =
      negative ? fixWideNegativeLimit() : fixWidePositiveLimit();
  if (fixWideCompare(factorValue, limit) > 0) fixOverflow();
  const UInt128 threshold = limit / factorValue;
  if (fixU256Compare(product, fixU256FromU128(threshold)) > 0) fixOverflow();
  UInt128 productValue;
  if (!fixU256FitsU128(product, productValue)) fixOverflow();
  const UInt128 scaled = productValue * factorValue;
  return negative ? fixWideNegate(scaled) : scaled;
}
inline UInt128 fixMultiplyToWide(UInt128 a, UInt128 b, std::int64_t radix,
                                 std::int64_t targetPower,
                                 std::int64_t naturalPower) {
  if (targetPower <= naturalPower) {
    const FixFactor divisor = fixPowFactor(radix, naturalPower - targetPower);
    return fixMulWideRounded(a, b, divisor);
  }
  return fixWideMulScaleUp(a, b, radix, targetPower - naturalPower);
}
inline std::string fixBaseDigitsWide(UInt128 value, std::uint64_t base) {
  if (fixWideZero(value)) return "0";
  const char* alphabet = "0123456789abcdefghijklmnopqrstuvwxyz";
  const UInt128 divisor(base);
  std::string digits;
  while (!fixWideZero(value)) {
    const UInt128 quotient = value / divisor;
    const UInt128 remainder = value % divisor;
    digits.push_back(alphabet[static_cast<std::size_t>(remainder.lo)]);
    value = quotient;
  }
  std::reverse(digits.begin(), digits.end());
  return digits;
}
inline UInt128 fixWideDivSmall(UInt128 value, std::uint64_t divisor) {
  return value / UInt128(divisor);
}
inline UInt128 fixWideModSmall(UInt128 value, std::uint64_t divisor) {
  return value % UInt128(divisor);
}
inline UInt128 fixWideMulSmall(UInt128 value, std::uint64_t factor) {
  return value * UInt128(factor);
}
inline UInt128 fixWideMulSmallChecked(UInt128 value, std::uint64_t factor) {
  bool overflow = false;
  const FixU256 product = fixU256MulU64(fixU256FromU128(value), factor, overflow);
  if (overflow) fixOverflow();
  UInt128 result;
  if (!fixU256FitsU128(product, result)) fixOverflow();
  return result;
}
// ---------------------------------------------------------------------------
// 256-bit fixed-point transcendental engine.
//
// `FixQ` is a signed fixed-point value `mag / 2^Frac` with an explicit sign
// bit (the 256-bit magnitude is never interpreted as two's complement). The
// fractional width is 192 for every raw shape up to @Length(64) and 128 for
// @Length(128). 192 guard bits leave roughly 64 bits of headroom above the
// 64-bit integer part of the largest representable intermediate, so every
// elementary operation can be rounded to the nearest Q unit without losing a
// final raw bit; the 128-bit shape deliberately trades headroom for range.
//
// exp/log use the textbook range reductions, evaluated entirely with integer
// arithmetic:
//   ln(x) = ln(m) + e*ln2, x = m*2^e, m in [1,2)
//         = 2*(z + z^3/3 + z^5/5 + ...) + e*ln2, z = (m-1)/(m+1) in [0,1/3]
//   exp(w) = 2^k * exp(r), w = k*ln2 + r, |r| <= ln2/2
//          = 2^k * (1 + r + r^2/2! + ...)
// ln2 and ln(radix) are themselves produced by the atanh series, so the
// generated program needs no host floating-point constant and no `long
// double` on the 64-bit numerics path. The series run until a term rounds to
// zero, which bounds the truncation error below one Q unit.
//
// Error budget for shapes up to @Length(64) (Frac = 192):
//   * each Q add/mul/div rounds within 1/2 unit of 2^-192 and at most ~300
//     rounded operations run per transcendental, so an elementary ln has an
//     absolute error below 2^-174;
//   * a representable logarithm has a shape scale <= 2^63, hence less than
//     2^-111 raw units of error before the final half-away rounding;
//   * exp and sqrt-like results are evaluated directly in raw units with less
//     than 2^-180 raw units of error, i.e. comfortably below 0.5 ULP;
//   * pow evaluates t = y*ln(base) and exp(t + power*ln(radix)). For a base
//     shape up to 64 bits |ln(base)| >= 2^-64, so |y| stays below 2^73 for
//     any representable result and the raw error is below 2^-37 ULP.
// A @Length(128) base may sit as close to 1 as 2^-126; that cross-shape
// corner (huge exponent, near-1 128-bit base) has the documented bound
// |y|*2^-174 amplified by the 2^63 raw range, about 2^25 raw units worst
// case. It is still vastly tighter than rounding the base through a 53-bit
// `long double` (old path: ~2^-53 relative error on the base alone).
//
// For @Length(128) (Frac = 128) the same operation count leaves ~2^-120
// relative error: at most a few tens of raw units near the 2^127 raw limit
// and about one raw unit when the logarithm is only a few Q units. This is a
// documented error bound rather than a 0.5 ULP claim at 128 bits.
// ---------------------------------------------------------------------------
constexpr int fixQFrac64 = 192;
constexpr int fixQFrac128 = 128;

struct FixQ {
  FixU256 mag;
  bool neg = false;
};

inline int fixBitLength64(std::uint64_t value) {
  int bits = 0;
  while (value != 0) {
    ++bits;
    value >>= 1;
  }
  return bits;
}
inline int fixU256BitLength(const FixU256& value) {
  for (int index = 3; index >= 0; --index) {
    if (value.words[index] != 0) {
      return index * 64 + fixBitLength64(value.words[index]);
    }
  }
  return 0;
}
inline int fixU128BitLength(const UInt128& value) {
  return value.hi != 0 ? 64 + fixBitLength64(value.hi)
                       : fixBitLength64(value.lo);
}
inline FixU256 fixU256Shl(const FixU256& value, int amount) {
  FixU256 result;
  if (amount <= 0) return value;
  if (amount >= 256) return result;
  const int wordShift = amount / 64;
  const int bitShift = amount % 64;
  for (int index = 3; index >= 0; --index) {
    const int source = index - wordShift;
    if (source < 0) continue;
    std::uint64_t word = value.words[source] << bitShift;
    if (bitShift != 0 && source - 1 >= 0) {
      word |= value.words[source - 1] >> (64 - bitShift);
    }
    result.words[index] = word;
  }
  return result;
}
inline bool fixU256ShlChecked(const FixU256& value, int amount,
                              FixU256& out) {
  out = fixU256Shl(value, amount);
  if (amount >= 256) return !fixU256Zero(value);
  for (int bit = 256 - amount; bit < 256; ++bit) {
    if (fixU256Bit(value, bit)) return true;
  }
  return false;
}
inline FixU256 fixU256Shr(const FixU256& value, int amount) {
  FixU256 result;
  if (amount <= 0) return value;
  if (amount >= 256) return result;
  const int wordShift = amount / 64;
  const int bitShift = amount % 64;
  for (int index = 0; index < 4; ++index) {
    const int source = index + wordShift;
    if (source >= 4) continue;
    std::uint64_t word = value.words[source] >> bitShift;
    if (bitShift != 0 && source + 1 < 4) {
      word |= value.words[source + 1] << (64 - bitShift);
    }
    result.words[index] = word;
  }
  return result;
}
inline bool fixQIsZero(const FixQ& value) { return fixU256Zero(value.mag); }
inline FixQ fixQNegate(const FixQ& value) {
  FixQ result = value;
  if (!fixQIsZero(result)) result.neg = !result.neg;
  return result;
}
// Adds two Q values; `overflow` reports a carry out of the 256-bit magnitude,
// which is only reachable for an intermediate with |value| >= 2^(256-Frac).
inline FixQ fixQAdd(const FixQ& a, const FixQ& b, bool& overflow) {
  overflow = false;
  if (a.neg == b.neg) {
    FixQ result;
    result.neg = a.neg;
    std::uint64_t carry = 0;
    for (int index = 0; index < 4; ++index) {
      const std::uint64_t partial = a.mag.words[index] + b.mag.words[index];
      const std::uint64_t carry0 = partial < a.mag.words[index] ? 1 : 0;
      const std::uint64_t sum = partial + carry;
      const std::uint64_t carry1 = sum < partial ? 1 : 0;
      result.mag.words[index] = sum;
      carry = carry0 | carry1;
    }
    if (carry != 0) overflow = true;
    return result;
  }
  const int comparison = fixU256Compare(a.mag, b.mag);
  if (comparison == 0) return FixQ{};
  if (comparison > 0) {
    FixQ result;
    result.mag = fixU256Sub(a.mag, b.mag);
    result.neg = a.neg;
    return result;
  }
  FixQ result;
  result.mag = fixU256Sub(b.mag, a.mag);
  result.neg = b.neg;
  return result;
}
inline FixQ fixQSub(const FixQ& a, const FixQ& b, bool& overflow) {
  return fixQAdd(a, fixQNegate(b), overflow);
}
inline FixQ fixQMulU64(const FixQ& value, std::uint64_t factor,
                       bool& overflow) {
  overflow = false;
  if (fixQIsZero(value) || factor == 0) return FixQ{};
  FixQ result;
  result.mag = fixU256MulU64(value.mag, factor, overflow);
  result.neg = value.neg && !fixU256Zero(result.mag);
  return result;
}
inline FixQ fixQMulI64(const FixQ& value, std::int64_t factor,
                       bool& overflow) {
  overflow = false;
  if (fixQIsZero(value) || factor == 0) return FixQ{};
  const bool negative = value.neg != (factor < 0);
  FixQ result = fixQMulU64(value, fixAbsU(factor), overflow);
  result.neg = negative && !fixQIsZero(result);
  return result;
}
inline FixQ fixQMulU128(const FixQ& value, const UInt128& factor,
                        bool& overflow) {
  overflow = false;
  if (fixQIsZero(value) || (factor.lo == 0 && factor.hi == 0)) return FixQ{};
  std::uint64_t product[6] = {0, 0, 0, 0, 0, 0};
  const std::uint64_t rhs[2] = {factor.lo, factor.hi};
  for (int i = 0; i < 4; ++i) {
    std::uint64_t carry = 0;
    for (int j = 0; j < 2; ++j) {
      std::uint64_t high = 0;
      const std::uint64_t low = fixMul64(value.mag.words[i], rhs[j], high);
      const std::uint64_t sum = product[i + j] + low;
      std::uint64_t extra = sum < low ? 1 : 0;
      const std::uint64_t sumWithCarry = sum + carry;
      extra += sumWithCarry < sum ? 1 : 0;
      product[i + j] = sumWithCarry;
      carry = high + extra;
    }
    int index = i + 2;
    while (carry != 0 && index < 6) {
      const std::uint64_t sum = product[index] + carry;
      carry = sum < carry ? 1 : 0;
      product[index] = sum;
      ++index;
    }
    if (carry != 0) overflow = true;
  }
  if (product[4] != 0 || product[5] != 0) overflow = true;
  FixQ result;
  for (int index = 0; index < 4; ++index) result.mag.words[index] = product[index];
  result.neg = value.neg && !fixU256Zero(result.mag);
  return result;
}
// Multiplies two Q magnitudes and keeps the high 256 bits of the 512-bit
// product rounded to the nearest Q unit. Only `Frac` 128 and 192 are used, so
// both are multiples of 64 and the shift is a whole-limb move.
template <int Frac>
inline FixQ fixQMul(const FixQ& a, const FixQ& b, bool& overflow) {
  static_assert(Frac % 64 == 0, "Q fractional width must be a limb multiple");
  overflow = false;
  if (fixQIsZero(a) || fixQIsZero(b)) return FixQ{};
  std::uint64_t product[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  for (int i = 0; i < 4; ++i) {
    std::uint64_t carry = 0;
    for (int j = 0; j < 4; ++j) {
      std::uint64_t high = 0;
      const std::uint64_t low = fixMul64(a.mag.words[i], b.mag.words[j], high);
      const std::uint64_t sum = product[i + j] + low;
      std::uint64_t extra = sum < low ? 1 : 0;
      const std::uint64_t sumWithCarry = sum + carry;
      extra += sumWithCarry < sum ? 1 : 0;
      product[i + j] = sumWithCarry;
      carry = high + extra;
    }
    int index = i + 4;
    while (carry != 0 && index < 8) {
      const std::uint64_t sum = product[index] + carry;
      carry = sum < carry ? 1 : 0;
      product[index] = sum;
      ++index;
    }
    if (carry != 0) overflow = true;
  }
  constexpr int wordShift = Frac / 64;
  FixQ result;
  for (int index = 0; index < 4; ++index) {
    result.mag.words[index] = product[wordShift + index];
  }
  for (int index = wordShift + 4; index < 8; ++index) {
    if (product[index] != 0) overflow = true;
  }
  if ((product[wordShift - 1] >> 63) != 0) {
    bool carryOut = false;
    result.mag = fixU256AddOne(result.mag, carryOut);
    if (carryOut) overflow = true;
  }
  result.neg = a.neg != b.neg;
  if (fixU256Zero(result.mag)) result.neg = false;
  return result;
}
#if defined(__SIZEOF_INT128__)
inline std::uint64_t fixDiv128By64(std::uint64_t high, std::uint64_t low,
                                   std::uint64_t divisor,
                                   std::uint64_t& remainder) {
  const unsigned __int128 numerator =
      (static_cast<unsigned __int128>(high) << 64) | low;
  remainder = static_cast<std::uint64_t>(numerator % divisor);
  return static_cast<std::uint64_t>(numerator / divisor);
}
#elif defined(_MSC_VER) && !defined(__clang__) && \
    (defined(_M_X64) || defined(_M_ARM64))
inline std::uint64_t fixDiv128By64(std::uint64_t high, std::uint64_t low,
                                   std::uint64_t divisor,
                                   std::uint64_t& remainder) {
  return _udiv128(high, low, divisor, &remainder);
}
#else
inline std::uint64_t fixDiv128By64(std::uint64_t high, std::uint64_t low,
                                   std::uint64_t divisor,
                                   std::uint64_t& remainder) {
  // Portable fallback: high < divisor keeps the quotient in 64 bits.
  std::uint64_t quotient = 0;
  remainder = 0;
  for (int bit = 127; bit >= 0; --bit) {
    const std::uint64_t next =
        bit >= 64 ? ((high >> (bit - 64)) & 1ULL) : ((low >> bit) & 1ULL);
    const bool carry = (remainder >> 63) != 0;
    remainder = (remainder << 1) | next;
    if (carry || remainder >= divisor) {
      remainder -= divisor;
      if (bit < 64) quotient |= (1ULL << bit);
    }
  }
  return quotient;
}
#endif
// Divides a Q magnitude by a small integer, rounding half away from zero.
inline FixQ fixQDivU64(const FixQ& value, std::uint64_t divisor) {
  if (divisor == 0) fixOverflow();
  if (fixQIsZero(value)) return value;
  FixQ result;
  std::uint64_t remainder = 0;
  for (int index = 3; index >= 0; --index) {
    result.mag.words[index] = fixDiv128By64(
        remainder, value.mag.words[index], divisor, remainder);
  }
  if (remainder != 0 && remainder >= divisor - remainder) {
    bool carryOut = false;
    result.mag = fixU256AddOne(result.mag, carryOut);
    if (carryOut) fixOverflow();
  }
  result.neg = value.neg && !fixU256Zero(result.mag);
  return result;
}
// Q/Q -> Q: (a<<Frac)/b, rounded half away from zero. Returns false (with
// `overflow` set) when the quotient needs more than 256 bits.
template <int Frac>
inline FixQ fixQDiv(const FixQ& a, const FixQ& b, bool& overflow) {
  static_assert(Frac % 64 == 0, "Q fractional width must be a limb multiple");
  overflow = false;
  if (fixQIsZero(b)) {
    overflow = true;
    return FixQ{};
  }
  if (fixQIsZero(a)) return FixQ{};
  // q = a*2^Frac/b fits 256 bits iff a < b*2^(256-Frac).
  constexpr int limitShift = 256 - Frac;
  std::uint64_t bound[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  {
    constexpr int wordShift = limitShift / 64;
    constexpr int bitShift = limitShift % 64;
    for (int i = 0; i < 4; ++i) {
      bound[i + wordShift] |= b.mag.words[i] << bitShift;
      if constexpr (bitShift != 0) {
        bound[i + wordShift + 1] |= b.mag.words[i] >> (64 - bitShift);
      }
    }
  }
  bool highBound = false;
  for (int index = 4; index < 8; ++index) {
    if (bound[index] != 0) {
      highBound = true;
      break;
    }
  }
  bool fits = highBound;
  if (!highBound) {
    // a < b*2^(256-Frac); equality means q == 2^256 and does not fit.
    fits = false;
    for (int index = 3; index >= 0; --index) {
      if (a.mag.words[index] < bound[index]) {
        fits = true;
        break;
      }
      if (a.mag.words[index] > bound[index]) break;
    }
  }
  if (!fits) {
    overflow = true;
    return FixQ{};
  }
  std::uint64_t numerator[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  constexpr int wordShift = Frac / 64;
  for (int i = 0; i < 4; ++i) numerator[i + wordShift] = a.mag.words[i];
  constexpr int totalBits = 256 + Frac;
  FixU256 quotient;
  FixU256 remainder;
  for (int bit = totalBits - 1; bit >= 0; --bit) {
    const bool carry = (remainder.words[3] >> 63) != 0;
    remainder = fixU256Shl1(remainder);
    const std::uint64_t next =
        (numerator[bit / 64] >> (bit % 64)) & 1ULL;
    remainder.words[0] |= next;
    if (carry || fixU256Compare(remainder, b.mag) >= 0) {
      remainder = fixU256Sub(remainder, b.mag);
      if (bit < 256) {
        fixU256SetBit(quotient, bit);
      } else {
        overflow = true;
      }
    }
  }
  if (overflow) return FixQ{};
  if (!fixU256Zero(remainder)) {
    bool roundUp = false;
    if ((remainder.words[3] >> 63) != 0) {
      roundUp = true;
    } else {
      roundUp = fixU256Compare(fixU256Shl1(remainder), b.mag) >= 0;
    }
    if (roundUp) {
      bool carryOut = false;
      quotient = fixU256AddOne(quotient, carryOut);
      if (carryOut) overflow = true;
    }
  }
  FixQ result;
  result.mag = quotient;
  result.neg = a.neg != b.neg;
  if (fixU256Zero(result.mag)) result.neg = false;
  return result;
}
inline FixQ fixQShiftRight(const FixQ& value, int amount) {
  if (amount <= 0) return value;
  if (fixQIsZero(value)) return value;
  if (amount >= 256) return FixQ{};
  FixQ result;
  result.mag = fixU256Shr(value.mag, amount);
  const int roundIndex = amount - 1;
  const bool roundUp =
      ((value.mag.words[roundIndex / 64] >> (roundIndex % 64)) & 1ULL) != 0;
  if (roundUp) {
    bool carryOut = false;
    result.mag = fixU256AddOne(result.mag, carryOut);
  }
  result.neg = value.neg && !fixU256Zero(result.mag);
  return result;
}
inline bool fixQShiftLeft(const FixQ& value, int amount, FixQ& out) {
  if (fixQIsZero(value)) {
    out = FixQ{};
    return false;
  }
  if (amount <= 0) {
    out = value;
    return false;
  }
  if (amount >= 256) return true;
  const bool overflow = fixU256ShlChecked(value.mag, amount, out.mag);
  out.neg = value.neg && !fixU256Zero(out.mag);
  return overflow;
}
template <int Frac>
inline FixQ fixQMakeFromI64(std::int64_t value) {
  FixQ result;
  if (value == 0) return result;
  result.neg = value < 0;
  result.mag = fixU256Shl(makeFixU256(fixAbsU(value)), Frac);
  return result;
}
// Rounds a Q value to the nearest int64 raw, half away from zero.
template <int Frac>
inline std::int64_t fixQToI64(const FixQ& value) {
  const FixU256 whole = fixU256Shr(value.mag, Frac);
  if (whole.words[1] != 0 || whole.words[2] != 0 || whole.words[3] != 0) {
    fixOverflow();
  }
  std::uint64_t magnitude = whole.words[0];
  constexpr int roundIndex = Frac - 1;
  const bool roundUp =
      ((value.mag.words[roundIndex / 64] >> (roundIndex % 64)) & 1ULL) != 0;
  if (roundUp) {
    if (magnitude == std::numeric_limits<std::uint64_t>::max()) fixOverflow();
    ++magnitude;
  }
  if (!value.neg) {
    if (magnitude >
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
      fixOverflow();
    }
    return static_cast<std::int64_t>(magnitude);
  }
  const std::uint64_t negativeLimit =
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1;
  if (magnitude > negativeLimit) fixOverflow();
  if (magnitude == negativeLimit) {
    return std::numeric_limits<std::int64_t>::min();
  }
  return -static_cast<std::int64_t>(magnitude);
}
// Rounds a 128-fraction Q value to the two's-complement 128-bit raw.
template <int Frac>
inline UInt128 fixQToU128Raw(const FixQ& value) {
  static_assert(Frac == 128, "the 128-bit raw converter uses 128 guard bits");
  UInt128 magnitude;
  magnitude.lo = value.mag.words[2];
  magnitude.hi = value.mag.words[3];
  const bool roundUp = (value.mag.words[1] >> 63) != 0;
  if (roundUp) {
    if (magnitude.hi == ~static_cast<std::uint64_t>(0) &&
        magnitude.lo == ~static_cast<std::uint64_t>(0)) {
      fixOverflow();
    }
    ++magnitude.lo;
    if (magnitude.lo == 0) ++magnitude.hi;
  }
  if (!value.neg) {
    if ((magnitude.hi >> 63) != 0) fixOverflow();
    return magnitude;
  }
  if (magnitude.hi > 0x8000000000000000ULL ||
      (magnitude.hi == 0x8000000000000000ULL && magnitude.lo != 0)) {
    fixOverflow();
  }
  if (magnitude.hi == 0x8000000000000000ULL) return magnitude;
  UInt128 result;
  result.lo = ~magnitude.lo + 1;
  result.hi = ~magnitude.hi + (result.lo == 0 ? 1ULL : 0ULL);
  return result;
}
// 2*atanh(z) = ln((1+z)/(1-z)); z in [0,1/3] for the [1,2) mantissa range.
template <int Frac>
inline FixQ fixQLnAtanh(const FixQ& z) {
  if (fixQIsZero(z)) return FixQ{};
  bool overflow = false;
  const FixQ squared = fixQMul<Frac>(z, z, overflow);
  FixQ sum = z;
  FixQ term = z;
  for (int power = 1; power <= 96; ++power) {
    term = fixQMul<Frac>(term, squared, overflow);
    if (fixQIsZero(term)) break;
    const FixQ add = fixQDivU64(term, 2ULL * power + 1);
    sum = fixQAdd(sum, add, overflow);
  }
  return fixQMulU64(sum, 2, overflow);
}
// exp(r), |r| <= ln2/2, by its Taylor series.
template <int Frac>
inline FixQ fixQExpSeries(const FixQ& r) {
  FixQ sum = fixQMakeFromI64<Frac>(1);
  FixQ term = sum;
  for (int n = 1; n <= 96; ++n) {
    bool overflow = false;
    term = fixQMul<Frac>(term, r, overflow);
    term = fixQDivU64(term, static_cast<std::uint64_t>(n));
    if (fixQIsZero(term)) break;
    sum = fixQAdd(sum, term, overflow);
  }
  return sum;
}
// ln2 = 2*atanh(1/3), so the constant is derived from the same series.
template <int Frac>
inline FixQ fixQLn2() {
  FixQ third;
  third.mag = fixU256Shl(makeFixU256(1), Frac);
  third = fixQDivU64(third, 3);
  return fixQLnAtanh<Frac>(third);
}
// Natural log of a positive integer, ln(m) + e*ln2 with m in [1,2).
template <int Frac>
inline FixQ fixQLnInt(const UInt128& value) {
  if (fixWideZero(value)) fixDomain();
  const int exponent = fixU128BitLength(value) - 1;
  FixU256 mantissa = fixU256FromU128(value);
  if (exponent <= Frac) {
    mantissa = fixU256Shl(mantissa, Frac - exponent);
  } else {
    mantissa = fixU256Shr(mantissa, exponent - Frac);
  }
  FixQ m;
  m.mag = mantissa;
  const FixQ one = fixQMakeFromI64<Frac>(1);
  bool overflow = false;
  const FixQ numerator = fixQSub(m, one, overflow);
  if (overflow) fixOverflow();
  const FixQ denominator = fixQAdd(m, one, overflow);
  if (overflow) fixOverflow();
  const FixQ z = fixQDiv<Frac>(numerator, denominator, overflow);
  if (overflow) fixOverflow();
  const FixQ lnMantissa = fixQLnAtanh<Frac>(z);
  const FixQ lnTwo = fixQLn2<Frac>();
  const FixQ scaled = fixQMulI64(lnTwo, exponent, overflow);
  if (overflow) fixOverflow();
  const FixQ result = fixQAdd(lnMantissa, scaled, overflow);
  if (overflow) fixOverflow();
  return result;
}
// ln(raw * radix^power) for a positive raw magnitude.
template <int Frac>
inline FixQ fixQLnFixValue(const UInt128& magnitude, std::int64_t power,
                           std::int64_t radix) {
  FixQ result = fixQLnInt<Frac>(magnitude);
  if (power != 0) {
    // x = raw * radix^(-power).
    const FixQ lnRadix = fixQLnInt<Frac>(UInt128(static_cast<std::uint64_t>(radix)));
    bool overflow = false;
    const FixQ offset = fixQMulI64(lnRadix, -power, overflow);
    if (overflow) fixOverflow();
    result = fixQAdd(result, offset, overflow);
    if (overflow) fixOverflow();
  }
  return result;
}
// ln(base) for a host double (the base itself is an exact binary value).
template <int Frac>
inline FixQ fixQLnDouble(double value) {
  if (!(value > 0.0)) fixDomain();
  if (!std::isfinite(value)) fixOverflow();
  int exponent = 0;
  const double fraction = std::frexp(value, &exponent);
  const std::uint64_t mantissa =
      static_cast<std::uint64_t>(std::ldexp(fraction, 53));
  FixQ m;
  m.mag = fixU256Shl(makeFixU256(mantissa), Frac - 52);
  const FixQ one = fixQMakeFromI64<Frac>(1);
  bool overflow = false;
  const FixQ numerator = fixQSub(m, one, overflow);
  if (overflow) fixOverflow();
  const FixQ denominator = fixQAdd(m, one, overflow);
  if (overflow) fixOverflow();
  const FixQ z = fixQDiv<Frac>(numerator, denominator, overflow);
  if (overflow) fixOverflow();
  const FixQ lnMantissa = fixQLnAtanh<Frac>(z);
  const FixQ lnTwo = fixQLn2<Frac>();
  const FixQ scaled = fixQMulI64(lnTwo, exponent - 1, overflow);
  if (overflow) fixOverflow();
  const FixQ result = fixQAdd(lnMantissa, scaled, overflow);
  if (overflow) fixOverflow();
  return result;
}
// Multiplies by radix^power (or divides when power is negative). `overflow`
// means the magnitude left the 256-bit Q range; every caller turns that into
// either an arithmetic overflow or an underflow to zero.
template <int Frac>
inline bool fixQScaleRadixPow(FixQ& value, std::int64_t power,
                              std::int64_t radix, bool& overflow) {
  overflow = false;
  if (power >= 0) {
    for (std::int64_t step = 0; step < power; ++step) {
      if (fixQIsZero(value)) return true;
      value = fixQMulU64(value, static_cast<std::uint64_t>(radix), overflow);
      if (overflow) return false;
    }
  } else {
    for (std::int64_t step = 0; step < -power; ++step) {
      if (fixQIsZero(value)) return true;
      value = fixQDivU64(value, static_cast<std::uint64_t>(radix));
    }
  }
  return true;
}
// Raw result of ln(x) in a shape with the given power/radix.
template <int Frac>
inline FixQ fixQLogValue(const FixQ& lnValue, std::int64_t power,
                         std::int64_t radix) {
  FixQ scaled = lnValue;
  bool overflow = false;
  if (!fixQScaleRadixPow<Frac>(scaled, power, radix, overflow)) fixOverflow();
  return scaled;
}
// Raw result of ln(x)/ln(base), scaled to the result shape.
template <int Frac>
inline FixQ fixQLogBaseValue(const FixQ& lnValue, const FixQ& lnBase,
                             std::int64_t power, std::int64_t radix) {
  bool overflow = false;
  if (power >= 0) {
    // Divide first: for a scale >= 1 a quotient above 2^64 can never come back
    // into range, and this keeps a large scale from overflowing prematurely.
    FixQ ratio = fixQDiv<Frac>(lnValue, lnBase, overflow);
    if (overflow) fixOverflow();
    if (!fixQScaleRadixPow<Frac>(ratio, power, radix, overflow)) fixOverflow();
    return ratio;
  }
  // Scale first: a tiny scale can reduce an otherwise huge quotient into range,
  // and a numerator that rounds to zero stays below 0.5 raw units because the
  // smallest |ln(base)| is far above the Q unit.
  FixQ numerator = lnValue;
  if (!fixQScaleRadixPow<Frac>(numerator, power, radix, overflow)) fixOverflow();
  if (fixQIsZero(numerator)) return FixQ{};
  FixQ ratio = fixQDiv<Frac>(numerator, lnBase, overflow);
  if (overflow) fixOverflow();
  return ratio;
}
// exp(w) as a Q value. Returns false when |exp(w)| leaves the 256-bit range.
template <int Frac>
inline bool fixQExpValue(const FixQ& w, FixQ& out) {
  out = FixQ{};
  if (fixQIsZero(w)) {
    out = fixQMakeFromI64<Frac>(1);
    return true;
  }
  const FixQ lnTwo = fixQLn2<Frac>();
  if (w.neg) {
    bool scaleOverflow = false;
    const FixQ twoLnTwo = fixQMulU64(lnTwo, 2, scaleOverflow);
    if (!scaleOverflow && fixU256Compare(w.mag, twoLnTwo.mag) > 0) {
      return true;  // exp(w) < e^-2 < 0.5, so the raw result rounds to zero
    }
  }
  bool overflow = false;
  const FixQ ratio = fixQDiv<Frac>(w, lnTwo, overflow);
  if (overflow) fixOverflow();
  const std::int64_t k = fixQToI64<Frac>(ratio);
  // exp(r) in [2^-0.5, 2^0.5]; |k| >= 130 is far outside every raw shape.
  if (k > 130) return false;
  if (k < -1) return true;
  const FixQ kLnTwo = fixQMulI64(lnTwo, k, overflow);
  if (overflow) fixOverflow();
  const FixQ r = fixQSub(w, kLnTwo, overflow);
  if (overflow) fixOverflow();
  const FixQ expR = fixQExpSeries<Frac>(r);
  if (k == -1) {
    out = fixQShiftRight(expR, 1);
    return true;
  }
  if (k == 0) {
    out = expR;
    return true;
  }
  FixQ shifted;
  if (fixQShiftLeft(expR, static_cast<int>(k), shifted)) return false;
  out = shifted;
  return true;
}
// t = ln(base) * y with y = signedRaw * exponentRadix^exponentPower. The raw
// product is exact; only the radix scaling introduces rounding. Returns false
// when |t| leaves the Q range (the caller maps the sign to overflow/zero).
template <int Frac>
inline bool fixQPowTerm(const FixQ& lnBase, const UInt128& exponentMagnitude,
                        bool exponentNegative, std::int64_t exponentPower,
                        std::int64_t exponentRadix, FixQ& term,
                        bool& termNegative) {
  bool overflow = false;
  term = fixQMulU128(lnBase, exponentMagnitude, overflow);
  termNegative = lnBase.neg != exponentNegative;
  if (overflow) return false;
  // y = raw * radix^(-power), so a positive shape power divides here and a
  // negative one multiplies.
  if (exponentPower >= 0) {
    for (std::int64_t step = 0; step < exponentPower; ++step) {
      if (fixQIsZero(term)) break;
      term = fixQDivU64(term, static_cast<std::uint64_t>(exponentRadix));
    }
  } else {
    for (std::int64_t step = 0; step < -exponentPower; ++step) {
      if (fixQIsZero(term)) break;
      term = fixQMulU64(term, static_cast<std::uint64_t>(exponentRadix),
                        overflow);
      if (overflow) return false;
    }
  }
  term.neg = termNegative && !fixQIsZero(term);
  return true;
}
// Same as fixQPowTerm but for a host double exponent, kept exact through its
// 53-bit mantissa and binary exponent.
template <int Frac>
inline bool fixQPowTermDouble(const FixQ& lnBase, double exponent,
                              FixQ& term, bool& termNegative) {
  int exponent2 = 0;
  const double fraction = std::frexp(std::fabs(exponent), &exponent2);
  const std::uint64_t mantissa =
      static_cast<std::uint64_t>(std::ldexp(fraction, 53));
  bool overflow = false;
  term = fixQMulU64(lnBase, mantissa, overflow);
  termNegative = lnBase.neg != (exponent < 0.0);
  if (overflow) return false;
  const int shift = exponent2 - 53;
  if (shift >= 0) {
    FixQ shifted;
    if (fixQShiftLeft(term, shift, shifted)) return false;
    term = shifted;
  } else {
    term = fixQShiftRight(term, -shift);
  }
  term.neg = termNegative && !fixQIsZero(term);
  return true;
}
// exp(t + power*ln(radix)): folds the result shape's scale into the exponent so
// the final conversion is a plain raw rounding.
template <int Frac>
inline bool fixQPowExpValue(const FixQ& term, std::int64_t power,
                            std::int64_t radix, FixQ& out) {
  FixQ w = term;
  if (power != 0) {
    const FixQ lnRadix =
        fixQLnInt<Frac>(UInt128(static_cast<std::uint64_t>(radix)));
    bool overflow = false;
    const FixQ offset = fixQMulI64(lnRadix, power, overflow);
    if (overflow) fixOverflow();
    bool addOverflow = false;
    w = fixQAdd(term, offset, addOverflow);
    if (addOverflow) {
      if (term.neg && offset.neg) {
        out = FixQ{};
        return true;
      }
      return false;
    }
  }
  return fixQExpValue<Frac>(w, out);
}
// Semantic value is raw * radix^(-power), so x == 1 needs raw == radix^power
// for a positive power and is impossible for a negative one (raw >= 1).
inline bool fixRawSemanticIsOne(const UInt128& magnitude, bool negative,
                                std::int64_t power, std::int64_t radix) {
  if (negative) return false;
  if (power == 0) return magnitude.lo == 1 && magnitude.hi == 0;
  if (power < 0) return false;
  UInt128 factor(1);
  for (std::int64_t step = 0; step < power; ++step) {
    if (fixWideCompare(factor, fixWidePositiveLimit() / UInt128(
                                    static_cast<std::uint64_t>(radix))) > 0) {
      return false;
    }
    factor = factor * UInt128(static_cast<std::uint64_t>(radix));
  }
  return fixWideEqual(factor, magnitude);
}
// Exact integrality test for a fix exponent (value = raw * radix^(-power)).
// `integral` also reports a true integer that does not fit int64, so domain
// checks stay exact even when the exponent itself is out of range.
inline bool fixExponentIntegral(const UInt128& raw, std::int64_t power,
                                std::int64_t radix, bool& integral,
                                std::int64_t& result) {
  integral = false;
  result = 0;
  const bool negative = fixWideNegative(raw);
  const UInt128 magnitude = fixWideAbs(raw);
  if (fixWideZero(magnitude)) {
    integral = true;
    return true;
  }
  UInt128 value;
  if (power >= 0) {
    UInt128 factor(1);
    for (std::int64_t step = 0; step < power; ++step) {
      if (fixWideCompare(factor, fixWidePositiveLimit() / UInt128(
                                    static_cast<std::uint64_t>(radix))) > 0) {
        return false;  // factor > |raw|, so the value is not an integer
      }
      factor = factor * UInt128(static_cast<std::uint64_t>(radix));
    }
    if (fixWideCompare(factor, magnitude) > 0) return false;
    if (!fixWideZero(magnitude % factor)) return false;
    value = magnitude / factor;
  } else {
    value = magnitude;
    for (std::int64_t step = 0; step < -power; ++step) {
      if (fixWideCompare(value, fixWidePositiveLimit() / UInt128(
                                    static_cast<std::uint64_t>(radix))) > 0) {
        integral = true;  // an integer, but beyond the 128-bit test range
        return false;
      }
      value = value * UInt128(static_cast<std::uint64_t>(radix));
    }
  }
  integral = true;
  if (value.hi != 0 ||
      value.lo >
          static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    return false;
  }
  result = negative ? -static_cast<std::int64_t>(value.lo)
                    : static_cast<std::int64_t>(value.lo);
  return true;
}
inline bool fixIntegralDouble(double value, std::int64_t& result) {
  if (!std::isfinite(value)) return false;
  if (value < -9223372036854775808.0 || value >= 9223372036854775808.0) {
    return false;
  }
  if (std::floor(value) != value) return false;
  result = static_cast<std::int64_t>(value);
  return true;
}
template <int Length>
struct FixRaw;
template <>
struct FixRaw<8> {
  using type = std::int8_t;
  using wide = std::int64_t;
  static bool inRange(std::int64_t value) { return value >= -128 && value <= 127; }
};
template <>
struct FixRaw<16> {
  using type = std::int16_t;
  using wide = std::int64_t;
  static bool inRange(std::int64_t value) {
    return value >= -32768 && value <= 32767;
  }
};
template <>
struct FixRaw<32> {
  using type = std::int32_t;
  using wide = std::int64_t;
  static bool inRange(std::int64_t value) {
    return value >= -2147483648LL && value <= 2147483647LL;
  }
};
template <>
struct FixRaw<64> {
  using type = std::int64_t;
  using wide = std::int64_t;
  static bool inRange(std::int64_t) { return true; }
};
template <>
struct FixRaw<128> {
  using type = UInt128;
  using wide = UInt128;
  static bool inRange(UInt128) { return true; }
};
template <std::int64_t Power, std::int64_t Radix, int Length>
struct Fix {
  static_assert(Radix >= 2, "fix radix must be >= 2");
  static_assert(Length == 8 || Length == 16 || Length == 32 || Length == 64 ||
                    Length == 128,
                "fix length must be 8, 16, 32, 64 or 128");
  static_assert(Power >= -63 && Power <= 63,
                "fix power must fit a 64-bit scale");
  using Raw = typename FixRaw<Length>::type;
  using Wide = typename FixRaw<Length>::wide;
  static constexpr std::int64_t power = Power;
  static constexpr std::int64_t radix = Radix;
  static constexpr int length = Length;
  static constexpr std::int64_t absPower = Power < 0 ? -Power : Power;
  static constexpr std::int64_t scale = fixIPow(Radix, absPower);
  static constexpr std::int64_t numerator = Power < 0 ? 1 : scale;
  static constexpr std::int64_t denominator = Power < 0 ? scale : 1;
  Raw raw = 0;
  Fix() = default;
  static Fix fromRaw(Wide value) {
    if (!FixRaw<Length>::inRange(value)) fixOverflow();
    Fix result;
    result.raw = static_cast<Raw>(value);
    return result;
  }
  /// @Length(128) literal bits: the two 64-bit limbs of a two's-complement
  /// 128-bit raw value.
  static Fix fromRawBits(std::uint64_t high, std::uint64_t low) {
    if constexpr (Length == 128) {
      Wide bits;
      bits.hi = high;
      bits.lo = low;
      return fromRaw(bits);
    } else {
      return fromRaw(static_cast<Wide>(static_cast<std::int64_t>(low)));
    }
  }
  /// Conversion results are computed in 128-bit space; this stores one in the
  /// target width, rejecting values that do not fit instead of truncating.
  static Fix fromRawWideBits(UInt128 bits) {
    if constexpr (Length == 128) {
      return fromRaw(bits);
    } else {
      const std::uint64_t extension =
          (bits.lo >> 63) != 0 ? ~static_cast<std::uint64_t>(0)
                               : static_cast<std::uint64_t>(0);
      if (bits.hi != extension) fixOverflow();
      return fromRaw(static_cast<std::int64_t>(bits.lo));
    }
  }
  static Fix fromInteger(std::int64_t value) {
    if constexpr (Length == 128) {
      UInt128 rawValue;
      if (Power >= 0) {
        rawValue = fixMulChecked(fixWideFromI64(value),
                                 fixWideFromI64(numerator));
      } else {
        rawValue = fixWideRoundDivRaw(fixWideFromI64(value),
                                      fixWideFromI64(denominator));
      }
      return fromRawWideBits(rawValue);
    } else {
      std::int64_t rawValue = 0;
      if (Power >= 0) {
        rawValue = fixMulChecked(value, numerator);
      } else {
        rawValue = fixRoundDiv(value, denominator);
      }
      return fromRaw(rawValue);
    }
  }
  static Fix fromDouble(double value) {
    if constexpr (Length == 128) {
      const long double scaled = static_cast<long double>(value) *
                                 static_cast<long double>(numerator) /
                                 static_cast<long double>(denominator);
      return fromRawWideBits(fixWideFromLongDouble(scaled));
    } else {
      const long double scaled =
          static_cast<long double>(value) *
          static_cast<long double>(numerator) /
          static_cast<long double>(denominator);
      if (!std::isfinite(static_cast<double>(scaled)) ||
          scaled > 9223372036854775807.0L ||
          scaled < -9223372036854775808.0L) {
        fixOverflow();
      }
      return fromRaw(static_cast<std::int64_t>(std::llroundl(scaled)));
    }
  }
  template <std::int64_t Power2, std::int64_t Radix2, int Length2>
  Fix(const Fix<Power2, Radix2, Length2>& other) {
    if constexpr (Length == 128 || Length2 == 128) {
      const Fix converted = fromRawWideBits(fixConvertRawWide(
          fixRawToU128(other.rawValue()), Power2, Radix2, Power, Radix));
      raw = converted.raw;
    } else {
      const std::int64_t value =
          fixConvertRaw(other.rawValue(), Power2, Radix2, Power, Radix);
      if (!FixRaw<Length>::inRange(value)) fixOverflow();
      raw = static_cast<Raw>(value);
    }
  }
  Fix(std::int64_t value) : raw(fromInteger(value).raw) {}
  Fix& operator=(std::int64_t value) {
    raw = fromInteger(value).raw;
    return *this;
  }
  Wide rawValue() const { return static_cast<Wide>(raw); }
  std::int64_t toInteger() const {
    if constexpr (Length == 128) {
      if (Power >= 0) {
        return fixWideToI64(
            fixWideTruncDivRaw(rawValue(), fixWideFromI64(numerator)));
      }
      return fixWideToI64(
          fixMulChecked(rawValue(), fixWideFromI64(denominator)));
    } else {
      if (Power >= 0) return fixTruncDiv(rawValue(), numerator);
      return fixMulChecked(rawValue(), denominator);
    }
  }
  double toFloat() const {
    if constexpr (Length == 128) {
      return static_cast<double>(fixWideToLongDouble(rawValue())) *
             (static_cast<double>(denominator) /
              static_cast<double>(numerator));
    } else {
      return static_cast<double>(rawValue()) *
             (static_cast<double>(denominator) /
              static_cast<double>(numerator));
    }
  }
  /// Widest semantic value used by the numeric method intrinsics. The raw
  /// arithmetic stays in the target width; this only feeds the approximation
  /// paths (fractional powers and logarithms) that are rounded to 0.5 ULP.
  long double toLongDouble() const {
    if constexpr (Length == 128) {
      return fixWideToLongDouble(rawValue()) *
             (static_cast<long double>(denominator) /
              static_cast<long double>(numerator));
    } else {
      return static_cast<long double>(rawValue()) *
             (static_cast<long double>(denominator) /
              static_cast<long double>(numerator));
    }
  }
  static long double maxSemantic() {
    if constexpr (Length == 128) {
      return fixWideToLongDouble(fixWidePositiveLimit()) *
             (static_cast<long double>(denominator) /
              static_cast<long double>(numerator));
    } else {
      return static_cast<long double>(std::numeric_limits<Raw>::max()) *
             (static_cast<long double>(denominator) /
              static_cast<long double>(numerator));
    }
  }
  /// Rounds a semantic value to the target raw width with 0.5 ULP, half away
  /// from zero. Overflow/domain checks happen at the call sites.
  static Fix fromLongDouble(long double value) {
    if constexpr (Length == 128) {
      const long double scaled = value *
                                 static_cast<long double>(numerator) /
                                 static_cast<long double>(denominator);
      return fromRawWideBits(fixWideFromLongDouble(scaled));
    } else {
      const long double scaled = value *
                                 static_cast<long double>(numerator) /
                                 static_cast<long double>(denominator);
      if (!std::isfinite(static_cast<double>(scaled)) ||
          scaled >= 9223372036854775808.0L ||
          scaled < -9223372036854775808.0L) {
        fixOverflow();
      }
      return fromRaw(static_cast<std::int64_t>(std::llroundl(scaled)));
    }
  }
  Fix absolute() const {
    if constexpr (Length == 128) {
      if (fixWideNegative(rawValue())) {
        return fromRaw(fixNegChecked(rawValue()));
      }
      return fromRaw(rawValue());
    } else {
      const std::int64_t value = rawValue();
      return fromRaw(value < 0 ? fixNegChecked(value) : value);
    }
  }
  Fix magnitude() const { return absolute(); }
  Fix negative() const { return fromRaw(fixNegChecked(rawValue())); }
};
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
Fix<(P1 > P2 ? P1 : P2), R, fixAddLength(L1, L2)> operator+(
    const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  using Result = Fix<(P1 > P2 ? P1 : P2), R, fixAddLength(L1, L2)>;
  using W = typename Result::Wide;
  const W alignedA = fixRescaleRaw(FixRawCast<W>::to(a.rawValue()),
                                   P1, Result::power, R);
  const W alignedB = fixRescaleRaw(FixRawCast<W>::to(b.rawValue()),
                                   P2, Result::power, R);
  return Result::fromRaw(fixAddChecked(alignedA, alignedB));
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
Fix<(P1 > P2 ? P1 : P2), R, fixAddLength(L1, L2)> operator-(
    const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  using Result = Fix<(P1 > P2 ? P1 : P2), R, fixAddLength(L1, L2)>;
  using W = typename Result::Wide;
  const W alignedA = fixRescaleRaw(FixRawCast<W>::to(a.rawValue()),
                                   P1, Result::power, R);
  const W alignedB = fixRescaleRaw(FixRawCast<W>::to(b.rawValue()),
                                   P2, Result::power, R);
  return Result::fromRaw(fixSubChecked(alignedA, alignedB));
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
Fix<(P1 > P2 ? P1 : P2), R, (L1 > L2 ? L1 : L2)> operator/(
    const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  using Result = Fix<(P1 > P2 ? P1 : P2), R, (L1 > L2 ? L1 : L2)>;
  using W = typename Result::Wide;
  return Result::fromRaw(fixDivideRaw(
      FixRawCast<W>::to(a.rawValue()),
      FixRawCast<W>::to(b.rawValue()), P1, P2, Result::power, R));
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
Fix<(P1 > P2 ? P1 : P2), R, (L1 > L2 ? L1 : L2)> operator%(
    const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  using Result = Fix<(P1 > P2 ? P1 : P2), R, (L1 > L2 ? L1 : L2)>;
  using W = typename Result::Wide;
  if (b.rawValue() == 0) {
    std::cerr << "fix remainder by zero\n";
    std::abort();
  }
  const W alignedA = fixRescaleRaw(FixRawCast<W>::to(a.rawValue()),
                                   P1, Result::power, R);
  const W alignedB = fixRescaleRaw(FixRawCast<W>::to(b.rawValue()),
                                   P2, Result::power, R);
  return Result::fromRaw(fixRawRemainder(alignedA, alignedB));
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
Fix<(P1 + P2), R, fixMulLength(L1, L2)> operator*(
    const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  using Result = Fix<(P1 + P2), R, fixMulLength(L1, L2)>;
  using W = typename Result::Wide;
  return Result::fromRaw(fixMulChecked(
      FixRawCast<W>::to(a.rawValue()),
      FixRawCast<W>::to(b.rawValue())));
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
bool operator==(const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  const std::int64_t power = P1 > P2 ? P1 : P2;
  return fixRawEqual(fixRescaleRaw(a.rawValue(), P1, power, R),
                     fixRescaleRaw(b.rawValue(), P2, power, R));
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
bool operator!=(const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  return !(a == b);
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
bool operator<(const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  const std::int64_t power = P1 > P2 ? P1 : P2;
  return fixRawLess(fixRescaleRaw(a.rawValue(), P1, power, R),
                    fixRescaleRaw(b.rawValue(), P2, power, R));
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
bool operator<=(const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  return !(b < a);
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
bool operator>(const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  return b < a;
}
template <std::int64_t P1, std::int64_t P2, std::int64_t R, int L1, int L2>
bool operator>=(const Fix<P1, R, L1>& a, const Fix<P2, R, L2>& b) {
  return !(a < b);
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator+(const Fix<P, R, L>& a, std::int64_t b) {
  return Fix<P, R, L>::fromRaw(
      fixAddChecked(a.rawValue(), Fix<P, R, L>::fromInteger(b).rawValue()));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator+(std::int64_t a, const Fix<P, R, L>& b) {
  return b + a;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator-(const Fix<P, R, L>& a, std::int64_t b) {
  return Fix<P, R, L>::fromRaw(
      fixSubChecked(a.rawValue(), Fix<P, R, L>::fromInteger(b).rawValue()));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator-(std::int64_t a, const Fix<P, R, L>& b) {
  return Fix<P, R, L>::fromRaw(
      fixSubChecked(Fix<P, R, L>::fromInteger(a).rawValue(), b.rawValue()));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator*(const Fix<P, R, L>& a, std::int64_t b) {
  using W = typename Fix<P, R, L>::Wide;
  return Fix<P, R, L>::fromRaw(
      fixMulChecked(a.rawValue(), FixRawCast<W>::to(b)));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator*(std::int64_t a, const Fix<P, R, L>& b) {
  using W = typename Fix<P, R, L>::Wide;
  return Fix<P, R, L>::fromRaw(
      fixMulChecked(FixRawCast<W>::to(a), b.rawValue()));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator/(const Fix<P, R, L>& a, std::int64_t b) {
  using W = typename Fix<P, R, L>::Wide;
  return Fix<P, R, L>::fromRaw(fixDivideRaw(
      a.rawValue(), FixRawCast<W>::to(b), P, 0, P, R));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator/(std::int64_t a, const Fix<P, R, L>& b) {
  using W = typename Fix<P, R, L>::Wide;
  return Fix<P, R, L>::fromRaw(fixDivideRaw(
      FixRawCast<W>::to(a), b.rawValue(), 0, P, P, R));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator%(const Fix<P, R, L>& a, std::int64_t b) {
  using W = typename Fix<P, R, L>::Wide;
  const W divisor = Fix<P, R, L>::fromInteger(b).rawValue();
  if (divisor == 0) {
    std::cerr << "fix remainder by zero\n";
    std::abort();
  }
  return Fix<P, R, L>::fromRaw(fixRawRemainder(a.rawValue(), divisor));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator-(const Fix<P, R, L>& a) {
  return Fix<P, R, L>::fromRaw(fixNegChecked(a.rawValue()));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator+(const Fix<P, R, L>& a) {
  return a;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator~(const Fix<P, R, L>& a) {
  if constexpr (L == 128) {
    return Fix<P, R, L>::fromRaw(fixWideNot(a.rawValue()));
  } else {
    const std::uint64_t bits =
        (~fixToBits(a.rawValue(), L)) & fixMaskFor(L);
    return Fix<P, R, L>::fromRaw(fixFromBits(bits, L));
  }
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator&(const Fix<P, R, L>& a, const Fix<P, R, L>& b) {
  if constexpr (L == 128) {
    return Fix<P, R, L>::fromRaw(fixWideAnd(a.rawValue(), b.rawValue()));
  } else {
    const std::uint64_t bits =
        fixToBits(a.rawValue(), L) & fixToBits(b.rawValue(), L);
    return Fix<P, R, L>::fromRaw(fixFromBits(bits, L));
  }
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator|(const Fix<P, R, L>& a, const Fix<P, R, L>& b) {
  if constexpr (L == 128) {
    return Fix<P, R, L>::fromRaw(fixWideOr(a.rawValue(), b.rawValue()));
  } else {
    const std::uint64_t bits =
        fixToBits(a.rawValue(), L) | fixToBits(b.rawValue(), L);
    return Fix<P, R, L>::fromRaw(fixFromBits(bits, L));
  }
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator^(const Fix<P, R, L>& a, const Fix<P, R, L>& b) {
  if constexpr (L == 128) {
    return Fix<P, R, L>::fromRaw(fixWideXor(a.rawValue(), b.rawValue()));
  } else {
    const std::uint64_t bits =
        fixToBits(a.rawValue(), L) ^ fixToBits(b.rawValue(), L);
    return Fix<P, R, L>::fromRaw(fixFromBits(bits, L));
  }
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator<<(const Fix<P, R, L>& a, std::int64_t count) {
  if (count < 0 || count >= L) fixOverflow();
  if constexpr (L == 128) {
    return Fix<P, R, L>::fromRaw(
        fixWideShl(a.rawValue(), static_cast<int>(count)));
  } else {
    const std::uint64_t bits =
        (fixToBits(a.rawValue(), L) << count) & fixMaskFor(L);
    return Fix<P, R, L>::fromRaw(fixFromBits(bits, L));
  }
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator>>(const Fix<P, R, L>& a, std::int64_t count) {
  if (count < 0) fixOverflow();
  if constexpr (L == 128) {
    return Fix<P, R, L>::fromRaw(
        fixWideShrArith(a.rawValue(), static_cast<int>(count)));
  } else {
    const std::int64_t value = a.rawValue();
    if (count >= 64) return Fix<P, R, L>::fromRaw(value < 0 ? -1 : 0);
    return Fix<P, R, L>::fromRaw(value >> count);
  }
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L>& operator++(Fix<P, R, L>& value) {
  using W = typename Fix<P, R, L>::Wide;
  const W step = FixRawCast<W>::to(fixIncrementRaw(P, R));
  value = Fix<P, R, L>::fromRaw(fixAddChecked(value.rawValue(), step));
  return value;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator++(Fix<P, R, L>& value, int) {
  Fix<P, R, L> previous = value;
  ++value;
  return previous;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L>& operator--(Fix<P, R, L>& value) {
  using W = typename Fix<P, R, L>::Wide;
  const W step = FixRawCast<W>::to(fixIncrementRaw(P, R));
  value = Fix<P, R, L>::fromRaw(fixSubChecked(value.rawValue(), step));
  return value;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> operator--(Fix<P, R, L>& value, int) {
  Fix<P, R, L> previous = value;
  --value;
  return previous;
}
template <std::int64_t P, std::int64_t R, int L, class U>
Fix<P, R, L>& operator+=(Fix<P, R, L>& a, const U& b) {
  a = Fix<P, R, L>(a + b);
  return a;
}
template <std::int64_t P, std::int64_t R, int L, class U>
Fix<P, R, L>& operator-=(Fix<P, R, L>& a, const U& b) {
  a = Fix<P, R, L>(a - b);
  return a;
}
template <std::int64_t P, std::int64_t R, int L, class U>
Fix<P, R, L>& operator*=(Fix<P, R, L>& a, const U& b) {
  a = Fix<P, R, L>(a * b);
  return a;
}
template <std::int64_t P, std::int64_t R, int L, class U>
Fix<P, R, L>& operator/=(Fix<P, R, L>& a, const U& b) {
  a = Fix<P, R, L>(a / b);
  return a;
}
template <std::int64_t P, std::int64_t R, int L, class U>
Fix<P, R, L>& operator%=(Fix<P, R, L>& a, const U& b) {
  a = Fix<P, R, L>(a % b);
  return a;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L>& operator&=(Fix<P, R, L>& a, const Fix<P, R, L>& b) {
  a = a & b;
  return a;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L>& operator|=(Fix<P, R, L>& a, const Fix<P, R, L>& b) {
  a = a | b;
  return a;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L>& operator^=(Fix<P, R, L>& a, const Fix<P, R, L>& b) {
  a = a ^ b;
  return a;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L>& operator<<=(Fix<P, R, L>& a, std::int64_t count) {
  a = a << count;
  return a;
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L>& operator>>=(Fix<P, R, L>& a, std::int64_t count) {
  a = a >> count;
  return a;
}
template <std::int64_t P, std::int64_t R, int L>
bool operator==(const Fix<P, R, L>& a, std::int64_t b) {
  return fixRawEqual(a.rawValue(), Fix<P, R, L>::fromInteger(b).rawValue());
}
template <std::int64_t P, std::int64_t R, int L>
bool operator==(std::int64_t a, const Fix<P, R, L>& b) {
  return b == a;
}
template <std::int64_t P, std::int64_t R, int L>
bool operator!=(const Fix<P, R, L>& a, std::int64_t b) {
  return !(a == b);
}
template <std::int64_t P, std::int64_t R, int L>
bool operator!=(std::int64_t a, const Fix<P, R, L>& b) {
  return !(b == a);
}
template <std::int64_t P, std::int64_t R, int L>
bool operator<(const Fix<P, R, L>& a, std::int64_t b) {
  return fixRawLess(a.rawValue(), Fix<P, R, L>::fromInteger(b).rawValue());
}
template <std::int64_t P, std::int64_t R, int L>
bool operator<(std::int64_t a, const Fix<P, R, L>& b) {
  return fixRawLess(Fix<P, R, L>::fromInteger(a).rawValue(), b.rawValue());
}
template <std::int64_t P, std::int64_t R, int L>
bool operator<=(const Fix<P, R, L>& a, std::int64_t b) {
  return !(b < a);
}
template <std::int64_t P, std::int64_t R, int L>
bool operator<=(std::int64_t a, const Fix<P, R, L>& b) {
  return !(b < a);
}
template <std::int64_t P, std::int64_t R, int L>
bool operator>(const Fix<P, R, L>& a, std::int64_t b) {
  return b < a;
}
template <std::int64_t P, std::int64_t R, int L>
bool operator>(std::int64_t a, const Fix<P, R, L>& b) {
  return b < a;
}
template <std::int64_t P, std::int64_t R, int L>
bool operator>=(const Fix<P, R, L>& a, std::int64_t b) {
  return !(a < b);
}
template <std::int64_t P, std::int64_t R, int L>
bool operator>=(std::int64_t a, const Fix<P, R, L>& b) {
  return !(a < b);
}
template <std::int64_t TargetPower, std::int64_t TargetRadix, int TargetLength,
          std::int64_t P1, int L1, std::int64_t P2, int L2>
Fix<TargetPower, TargetRadix, TargetLength> fixDivideTo(
    const Fix<P1, TargetRadix, L1>& a, const Fix<P2, TargetRadix, L2>& b) {
  using Target = Fix<TargetPower, TargetRadix, TargetLength>;
  if constexpr (TargetLength == 128 || L1 == 128 || L2 == 128) {
    return Target::fromRawWideBits(fixDivideRaw(
        fixRawToU128(a.rawValue()), fixRawToU128(b.rawValue()), P1, P2,
        TargetPower, TargetRadix));
  } else {
    return Target::fromRaw(fixDivideRaw(a.rawValue(), b.rawValue(), P1, P2,
                                        TargetPower, TargetRadix));
  }
}
template <std::int64_t TargetPower, std::int64_t TargetRadix, int TargetLength,
          std::int64_t P1, int L1>
Fix<TargetPower, TargetRadix, TargetLength> fixDivideIntTo(
    const Fix<P1, TargetRadix, L1>& a, std::int64_t b) {
  using Target = Fix<TargetPower, TargetRadix, TargetLength>;
  if constexpr (TargetLength == 128 || L1 == 128) {
    return Target::fromRawWideBits(fixDivideRaw(
        fixRawToU128(a.rawValue()), fixRawToU128(b), P1, 0, TargetPower,
        TargetRadix));
  } else {
    return Target::fromRaw(
        fixDivideRaw(a.rawValue(), b, P1, 0, TargetPower, TargetRadix));
  }
}
template <std::int64_t TargetPower, std::int64_t TargetRadix, int TargetLength,
          std::int64_t P2, int L2>
Fix<TargetPower, TargetRadix, TargetLength> fixIntDivideTo(
    std::int64_t a, const Fix<P2, TargetRadix, L2>& b) {
  using Target = Fix<TargetPower, TargetRadix, TargetLength>;
  if constexpr (TargetLength == 128 || L2 == 128) {
    return Target::fromRawWideBits(fixDivideRaw(
        fixRawToU128(a), fixRawToU128(b.rawValue()), 0, P2, TargetPower,
        TargetRadix));
  } else {
    return Target::fromRaw(
        fixDivideRaw(a, b.rawValue(), 0, P2, TargetPower, TargetRadix));
  }
}
inline std::int64_t fixPowerDivisor(std::int64_t radix,
                                    std::int64_t exponent) {
  std::int64_t factor = 1;
  for (std::int64_t i = 0; i < exponent; ++i) {
    if (factor > std::numeric_limits<std::int64_t>::max() / radix) {
      fixOverflow();
    }
    factor *= radix;
  }
  return factor;
}
inline std::int64_t fixLongDoubleToRaw(long double scaled) {
  if (!std::isfinite(static_cast<double>(scaled)) ||
      scaled > 9223372036854775807.0L ||
      scaled < -9223372036854775808.0L) {
    fixOverflow();
  }
  return static_cast<std::int64_t>(std::llroundl(scaled));
}
template <std::int64_t TargetPower, std::int64_t TargetRadix, int TargetLength,
          std::int64_t P1, int L1, std::int64_t P2, int L2>
Fix<TargetPower, TargetRadix, TargetLength> fixMultiplyTo(
    const Fix<P1, TargetRadix, L1>& a, const Fix<P2, TargetRadix, L2>& b) {
  using Target = Fix<TargetPower, TargetRadix, TargetLength>;
  if constexpr (TargetLength == 128 || L1 == 128 || L2 == 128) {
    return Target::fromRawWideBits(fixMultiplyToWide(
        fixRawToU128(a.rawValue()), fixRawToU128(b.rawValue()), TargetRadix,
        TargetPower, P1 + P2));
  } else {
    const std::int64_t naturalPower = P1 + P2;
    std::int64_t value = 0;
    if (TargetPower <= naturalPower) {
      const std::int64_t divisor =
          fixPowerDivisor(TargetRadix, naturalPower - TargetPower);
      value = fixMulWideRounded(a.rawValue(), b.rawValue(), divisor);
    } else {
      value = fixLongDoubleToRaw(
          static_cast<long double>(a.rawValue()) * b.rawValue() *
          fixScaleLD(TargetRadix, TargetPower - naturalPower));
    }
    return Target::fromRaw(value);
  }
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixPowResult(long double result) {
  if (std::isnan(result)) fixDomain();
  if (!std::isfinite(static_cast<double>(result))) fixOverflow();
  return Fix<P, R, L>::fromLongDouble(result);
}
// Integer exponents use exponentiation by squaring in the target shape: every
// multiply is rounded to 0.5 ULP at the final raw width, and a negative
// exponent takes the reciprocal in the same shape.
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixPowIntegerExponent(const Fix<P, R, L>& base,
                                   std::int64_t exponent) {
  if (exponent == 0) return Fix<P, R, L>::fromLongDouble(1.0L);
  const bool negative = exponent < 0;
  std::uint64_t magnitude =
      negative ? static_cast<std::uint64_t>(-(exponent + 1)) + 1
               : static_cast<std::uint64_t>(exponent);
  const UInt128 rawBits = fixRawToU128(base.rawValue());
  const UInt128 rawMagnitude = fixWideAbs(rawBits);
  const bool negativeResult =
      fixWideNegative(rawBits) && ((magnitude & 1U) != 0);
  UInt128 exact;
  if (fixExactPositivePower(rawMagnitude, magnitude, P, R, negativeResult,
                            exact)) {
    const Fix<P, R, L> positive = Fix<P, R, L>::fromRawWideBits(exact);
    if (!negative) return positive;
    return fixDivideTo<P, R, L>(Fix<0, R, L>::fromInteger(1), positive);
  }
  // Left-to-right binary exponentiation: start from the leading 1 bit so the
  // multiplicative identity is never needed. This also keeps negative powers
  // correct, where the shape cannot represent the semantic value 1.
  int highestBit = 0;
  for (std::uint64_t probe = magnitude; probe > 1; probe >>= 1) ++highestBit;
  Fix<P, R, L> result = base;
  for (int bit = highestBit - 1; bit >= 0; --bit) {
    result = fixMultiplyTo<P, R, L>(result, result);
    if (((magnitude >> static_cast<unsigned>(bit)) & 1U) != 0) {
      result = fixMultiplyTo<P, R, L>(result, base);
    }
  }
  if (negative) {
    // 1 / result, with the numerator written at power 0 so the division
    // helper rescales it to the target shape in wide arithmetic.
    return fixDivideTo<P, R, L>(Fix<0, R, L>::fromInteger(1), result);
  }
  return result;
}
// Converts a Q raw result into the requested fix shape. Shapes up to
// @Length(64) use the 192-fraction round; @Length(128) uses the 128-fraction
// round into its two's-complement raw.
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixQToFix(const FixQ& value) {
  if constexpr (L == 128) {
    return Fix<P, R, L>::fromRawWideBits(fixQToU128Raw<fixQFrac128>(value));
  } else {
    return Fix<P, R, L>::fromRaw(fixQToI64<fixQFrac64>(value));
  }
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixZeroFix() {
  if constexpr (L == 128) {
    return Fix<P, R, L>::fromRawWideBits(UInt128{});
  } else {
    return Fix<P, R, L>::fromRaw(0);
  }
}
// |base|^(+/-inf): the magnitude never comes back into range except for
// |base| == 1, which is an exact special case.
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixPowInfiniteBase(const Fix<P, R, L>& base,
                                bool exponentNegative) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  const UInt128 raw = fixRawToU128(base.rawValue());
  const UInt128 magnitude = fixWideAbs(raw);
  if (fixWideZero(magnitude)) {
    if (exponentNegative) fixOverflow();
    return fixZeroFix<P, R, L>();
  }
  if (fixRawSemanticIsOne(magnitude, false, P, R)) {
    return Fix<P, R, L>::fromInteger(1);
  }
  const FixQ lnBase = fixQLnFixValue<Frac>(magnitude, P, R);
  const bool grows = exponentNegative ? lnBase.neg : !lnBase.neg;
  if (grows) fixOverflow();
  return fixZeroFix<P, R, L>();
}
// Integer exponents use exponentiation by squaring in the target shape: every
// multiply is rounded to 0.5 ULP at the final raw width, and a negative
// exponent takes the reciprocal in the same shape.
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixPowAsBase(const Fix<P, R, L>& base,
                          std::int64_t exponent) {
  return fixPowIntegerExponent(base, exponent);
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixPowAsBase(const Fix<P, R, L>& base, double exponent) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  if (std::isnan(exponent)) fixDomain();
  const UInt128 raw = fixRawToU128(base.rawValue());
  const bool baseNegative = fixWideNegative(raw);
  const UInt128 magnitude = fixWideAbs(raw);
  if (std::isinf(exponent)) {
    return fixPowInfiniteBase(base, exponent < 0.0);
  }
  std::int64_t integral = 0;
  if (fixIntegralDouble(exponent, integral)) {
    return fixPowIntegerExponent(base, integral);
  }
  if (fixWideZero(magnitude)) {
    if (exponent > 0.0) return fixZeroFix<P, R, L>();
    fixOverflow();
  }
  if (baseNegative) fixDomain();
  if (fixRawSemanticIsOne(magnitude, false, P, R)) {
    return Fix<P, R, L>::fromInteger(1);
  }
  const FixQ lnBase = fixQLnFixValue<Frac>(magnitude, P, R);
  FixQ term;
  bool termNegative = false;
  if (!fixQPowTermDouble<Frac>(lnBase, exponent, term, termNegative)) {
    if (termNegative) return fixZeroFix<P, R, L>();
    fixOverflow();
  }
  FixQ result;
  if (!fixQPowExpValue<Frac>(term, P, R, result)) fixOverflow();
  return fixQToFix<P, R, L>(result);
}
template <std::int64_t P, std::int64_t R, int L, std::int64_t P2,
          std::int64_t R2, int L2>
Fix<P, R, L> fixPowAsBase(const Fix<P, R, L>& base,
                          const Fix<P2, R2, L2>& exponent) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  const UInt128 raw = fixRawToU128(base.rawValue());
  const bool baseNegative = fixWideNegative(raw);
  const UInt128 magnitude = fixWideAbs(raw);
  const UInt128 exponentRaw = fixRawToU128(exponent.rawValue());
  bool integral = false;
  std::int64_t integerExponent = 0;
  const bool fits =
      fixExponentIntegral(exponentRaw, P2, R2, integral, integerExponent);
  if (fits) return fixPowIntegerExponent(base, integerExponent);
  if (fixWideZero(magnitude)) {
    if (fixWideNegative(exponentRaw)) fixOverflow();
    return fixZeroFix<P, R, L>();
  }
  if (baseNegative) {
    if (integral) {
      // A true integer exponent too large for int64 keeps the historical
      // host-pow sign behaviour; the result is a range decision, not a
      // precision decision.
      return fixPowResult<P, R, L>(
          std::pow(base.toLongDouble(), exponent.toLongDouble()));
    }
    fixDomain();
  }
  if (fixRawSemanticIsOne(magnitude, false, P, R)) {
    return Fix<P, R, L>::fromInteger(1);
  }
  const FixQ lnBase = fixQLnFixValue<Frac>(magnitude, P, R);
  FixQ term;
  bool termNegative = false;
  if (!fixQPowTerm<Frac>(lnBase, fixWideAbs(exponentRaw),
                         fixWideNegative(exponentRaw), P2, R2, term,
                         termNegative)) {
    if (termNegative) return fixZeroFix<P, R, L>();
    fixOverflow();
  }
  FixQ result;
  if (!fixQPowExpValue<Frac>(term, P, R, result)) fixOverflow();
  return fixQToFix<P, R, L>(result);
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixPowAsExponential(const Fix<P, R, L>& exponent,
                                 std::int64_t base) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  const UInt128 exponentRaw = fixRawToU128(exponent.rawValue());
  bool integral = false;
  std::int64_t integerExponent = 0;
  const bool fits =
      fixExponentIntegral(exponentRaw, P, R, integral, integerExponent);
  if (fits) {
    if (integerExponent == 0) return Fix<P, R, L>::fromInteger(1);
    if (std::fabs(static_cast<long double>(base)) <=
        Fix<P, R, L>::maxSemantic()) {
      return fixPowIntegerExponent(Fix<P, R, L>::fromInteger(base),
                                   integerExponent);
    }
  }
  if (base == 0) {
    if (fixWideNegative(exponentRaw)) fixOverflow();
    if (fixWideZero(exponentRaw)) return Fix<P, R, L>::fromInteger(1);
    return fixZeroFix<P, R, L>();
  }
  if (base < 0) {
    if (integral) {
      return fixPowResult<P, R, L>(
          std::pow(static_cast<long double>(base), exponent.toLongDouble()));
    }
    fixDomain();
  }
  if (base == 1) return Fix<P, R, L>::fromInteger(1);
  const FixQ lnBase =
      fixQLnInt<Frac>(UInt128(static_cast<std::uint64_t>(base)));
  FixQ term;
  bool termNegative = false;
  if (!fixQPowTerm<Frac>(lnBase, fixWideAbs(exponentRaw),
                         fixWideNegative(exponentRaw), P, R, term,
                         termNegative)) {
    if (termNegative) return fixZeroFix<P, R, L>();
    fixOverflow();
  }
  FixQ result;
  if (!fixQPowExpValue<Frac>(term, P, R, result)) fixOverflow();
  return fixQToFix<P, R, L>(result);
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixPowAsExponential(const Fix<P, R, L>& exponent, double base) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  const UInt128 exponentRaw = fixRawToU128(exponent.rawValue());
  bool integral = false;
  std::int64_t integerExponent = 0;
  const bool fits =
      fixExponentIntegral(exponentRaw, P, R, integral, integerExponent);
  if (fits) {
    if (integerExponent == 0) return Fix<P, R, L>::fromInteger(1);
    if (std::floor(base) == base &&
        std::fabs(base) <= Fix<P, R, L>::maxSemantic()) {
      return fixPowIntegerExponent(Fix<P, R, L>::fromLongDouble(base),
                                   integerExponent);
    }
  }
  if (std::isnan(base)) fixDomain();
  if (std::isinf(base)) {
    if (fixWideZero(exponentRaw)) return Fix<P, R, L>::fromInteger(1);
    if (fixWideNegative(exponentRaw)) return fixZeroFix<P, R, L>();
    fixOverflow();
  }
  if (base == 0.0) {
    if (fixWideNegative(exponentRaw)) fixOverflow();
    if (fixWideZero(exponentRaw)) return Fix<P, R, L>::fromInteger(1);
    return fixZeroFix<P, R, L>();
  }
  if (base < 0.0) {
    if (integral) {
      return fixPowResult<P, R, L>(
          std::pow(base, exponent.toLongDouble()));
    }
    fixDomain();
  }
  if (base == 1.0) return Fix<P, R, L>::fromInteger(1);
  const FixQ lnBase = fixQLnDouble<Frac>(base);
  FixQ term;
  bool termNegative = false;
  if (!fixQPowTerm<Frac>(lnBase, fixWideAbs(exponentRaw),
                         fixWideNegative(exponentRaw), P, R, term,
                         termNegative)) {
    if (termNegative) return fixZeroFix<P, R, L>();
    fixOverflow();
  }
  FixQ result;
  if (!fixQPowExpValue<Frac>(term, P, R, result)) fixOverflow();
  return fixQToFix<P, R, L>(result);
}
template <std::int64_t P, std::int64_t R, int L, std::int64_t P2,
          std::int64_t R2, int L2>
Fix<P, R, L> fixPowAsExponential(const Fix<P, R, L>& exponent,
                                 const Fix<P2, R2, L2>& base) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  const UInt128 exponentRaw = fixRawToU128(exponent.rawValue());
  bool integral = false;
  std::int64_t integerExponent = 0;
  const bool fits =
      fixExponentIntegral(exponentRaw, P, R, integral, integerExponent);
  if (fits) {
    if (integerExponent == 0) return Fix<P, R, L>::fromInteger(1);
    if (std::fabs(base.toLongDouble()) <= Fix<P, R, L>::maxSemantic()) {
      return fixPowIntegerExponent(Fix<P, R, L>::fromLongDouble(
                                       base.toLongDouble()),
                                   integerExponent);
    }
  }
  const UInt128 baseRaw = fixRawToU128(base.rawValue());
  const bool baseNegative = fixWideNegative(baseRaw);
  const UInt128 baseMagnitude = fixWideAbs(baseRaw);
  if (fixWideZero(baseMagnitude)) {
    if (fixWideNegative(exponentRaw)) fixOverflow();
    if (fixWideZero(exponentRaw)) return Fix<P, R, L>::fromInteger(1);
    return fixZeroFix<P, R, L>();
  }
  if (baseNegative) {
    if (integral) {
      return fixPowResult<P, R, L>(
          std::pow(base.toLongDouble(), exponent.toLongDouble()));
    }
    fixDomain();
  }
  if (fixRawSemanticIsOne(baseMagnitude, false, P2, R2)) {
    return Fix<P, R, L>::fromInteger(1);
  }
  const FixQ lnBase = fixQLnFixValue<Frac>(baseMagnitude, P2, R2);
  FixQ term;
  bool termNegative = false;
  if (!fixQPowTerm<Frac>(lnBase, fixWideAbs(exponentRaw),
                         fixWideNegative(exponentRaw), P, R, term,
                         termNegative)) {
    if (termNegative) return fixZeroFix<P, R, L>();
    fixOverflow();
  }
  FixQ result;
  if (!fixQPowExpValue<Frac>(term, P, R, result)) fixOverflow();
  return fixQToFix<P, R, L>(result);
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixLogAsExponential(const Fix<P, R, L>& value) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  const UInt128 raw = fixRawToU128(value.rawValue());
  if (fixWideZero(raw) || fixWideNegative(raw)) fixDomain();
  const UInt128 magnitude = fixWideAbs(raw);
  if (fixRawSemanticIsOne(magnitude, false, P, R)) {
    return fixZeroFix<P, R, L>();
  }
  const FixQ lnValue = fixQLnFixValue<Frac>(magnitude, P, R);
  return fixQToFix<P, R, L>(fixQLogValue<Frac>(lnValue, P, R));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixLogAsBase(const Fix<P, R, L>& value, std::int64_t base) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  if (base <= 0 || base == 1) fixDomain();
  const UInt128 raw = fixRawToU128(value.rawValue());
  if (fixWideZero(raw) || fixWideNegative(raw)) fixDomain();
  const UInt128 magnitude = fixWideAbs(raw);
  if (fixRawSemanticIsOne(magnitude, false, P, R)) {
    return fixZeroFix<P, R, L>();
  }
  const FixQ lnValue = fixQLnFixValue<Frac>(magnitude, P, R);
  const FixQ lnBase =
      fixQLnInt<Frac>(UInt128(static_cast<std::uint64_t>(base)));
  return fixQToFix<P, R, L>(
      fixQLogBaseValue<Frac>(lnValue, lnBase, P, R));
}
template <std::int64_t P, std::int64_t R, int L>
Fix<P, R, L> fixLogAsBase(const Fix<P, R, L>& value, double base) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  if (!(base > 0.0) || base == 1.0) fixDomain();
  if (std::isnan(base)) fixDomain();
  const UInt128 raw = fixRawToU128(value.rawValue());
  if (fixWideZero(raw) || fixWideNegative(raw)) fixDomain();
  if (std::isinf(base)) return fixZeroFix<P, R, L>();
  const UInt128 magnitude = fixWideAbs(raw);
  if (fixRawSemanticIsOne(magnitude, false, P, R)) {
    return fixZeroFix<P, R, L>();
  }
  const FixQ lnValue = fixQLnFixValue<Frac>(magnitude, P, R);
  const FixQ lnBase = fixQLnDouble<Frac>(base);
  return fixQToFix<P, R, L>(
      fixQLogBaseValue<Frac>(lnValue, lnBase, P, R));
}
template <std::int64_t P, std::int64_t R, int L, std::int64_t P2,
          std::int64_t R2, int L2>
Fix<P, R, L> fixLogAsBase(const Fix<P, R, L>& value,
                          const Fix<P2, R2, L2>& base) {
  constexpr int Frac = L <= 64 ? fixQFrac64 : fixQFrac128;
  const UInt128 raw = fixRawToU128(value.rawValue());
  if (fixWideZero(raw) || fixWideNegative(raw)) fixDomain();
  const UInt128 baseRaw = fixRawToU128(base.rawValue());
  if (fixWideZero(baseRaw) || fixWideNegative(baseRaw)) fixDomain();
  const UInt128 magnitude = fixWideAbs(raw);
  const UInt128 baseMagnitude = fixWideAbs(baseRaw);
  if (fixRawSemanticIsOne(baseMagnitude, false, P2, R2)) fixDomain();
  if (fixRawSemanticIsOne(magnitude, false, P, R)) {
    return fixZeroFix<P, R, L>();
  }
  const FixQ lnValue = fixQLnFixValue<Frac>(magnitude, P, R);
  const FixQ lnBase = fixQLnFixValue<Frac>(baseMagnitude, P2, R2);
  return fixQToFix<P, R, L>(
      fixQLogBaseValue<Frac>(lnValue, lnBase, P, R));
}
template <std::int64_t TargetPower, std::int64_t TargetRadix, int TargetLength,
          std::int64_t P1, int L1>
Fix<TargetPower, TargetRadix, TargetLength> fixMultiplyIntTo(
    const Fix<P1, TargetRadix, L1>& a, std::int64_t b) {
  using Target = Fix<TargetPower, TargetRadix, TargetLength>;
  if constexpr (TargetLength == 128 || L1 == 128) {
    return Target::fromRawWideBits(fixMultiplyToWide(
        fixRawToU128(a.rawValue()), fixRawToU128(b), TargetRadix, TargetPower,
        P1));
  } else {
    std::int64_t value = 0;
    if (TargetPower <= P1) {
      const std::int64_t divisor =
          fixPowerDivisor(TargetRadix, P1 - TargetPower);
      value = fixMulWideRounded(a.rawValue(), b, divisor);
    } else {
      value = fixLongDoubleToRaw(
          static_cast<long double>(a.rawValue()) * b *
          fixScaleLD(TargetRadix, TargetPower - P1));
    }
    return Target::fromRaw(value);
  }
}
template <std::int64_t TargetPower, std::int64_t TargetRadix, int TargetLength,
          std::int64_t P2, int L2>
Fix<TargetPower, TargetRadix, TargetLength> fixIntMultiplyTo(
    std::int64_t a, const Fix<P2, TargetRadix, L2>& b) {
  using Target = Fix<TargetPower, TargetRadix, TargetLength>;
  if constexpr (TargetLength == 128 || L2 == 128) {
    return Target::fromRawWideBits(fixMultiplyToWide(
        fixRawToU128(a), fixRawToU128(b.rawValue()), TargetRadix, TargetPower,
        P2));
  } else {
    return fixMultiplyIntTo<TargetPower, TargetRadix, TargetLength>(b, a);
  }
}
template <std::int64_t Power, std::int64_t Radix, int Length>
void print(const Fix<Power, Radix, Length>& value) {
  static_assert(Radix >= 2 && Radix <= 36,
                "fix print supports radix 2..36");
  const std::uint64_t base = static_cast<std::uint64_t>(Radix);
  if constexpr (Length == 128) {
    const UInt128 raw = value.rawValue();
    const bool negative = fixWideNegative(raw);
    const UInt128 magnitude = negative ? fixWideNegate(raw) : raw;
    std::string whole;
    std::string fraction;
    if (Power >= 0) {
      const std::uint64_t denominator =
          static_cast<std::uint64_t>(Fix<Power, Radix, Length>::scale);
      whole = fixBaseDigitsWide(fixWideDivSmall(magnitude, denominator), base);
      UInt128 remainder = fixWideModSmall(magnitude, denominator);
      const char* alphabet = "0123456789abcdefghijklmnopqrstuvwxyz";
      for (std::int64_t i = 0; i < Power; ++i) {
        remainder = fixWideMulSmall(remainder, base);
        const UInt128 digitValue = fixWideDivSmall(remainder, denominator);
        fraction.push_back(alphabet[static_cast<std::size_t>(digitValue.lo)]);
        remainder = fixWideModSmall(remainder, denominator);
      }
      while (!fraction.empty() && fraction.back() == '0') {
        fraction.pop_back();
      }
    } else {
      const std::uint64_t factor =
          static_cast<std::uint64_t>(Fix<Power, Radix, Length>::scale);
      whole = fixBaseDigitsWide(fixWideMulSmallChecked(magnitude, factor), base);
    }
    if (negative) std::cout << '-';
    std::cout << whole;
    if (!fraction.empty()) std::cout << '.' << fraction;
    std::cout << '\n';
    return;
  } else {
    const std::int64_t raw = value.rawValue();
    const bool negative = raw < 0;
    const std::uint64_t magnitude = fixAbsU(raw);
    std::string whole;
    std::string fraction;
    if (Power >= 0) {
      const std::uint64_t denominator =
          static_cast<std::uint64_t>(Fix<Power, Radix, Length>::scale);
      whole = fixBaseDigits(magnitude / denominator, base);
      std::uint64_t remainder = magnitude % denominator;
      const char* alphabet = "0123456789abcdefghijklmnopqrstuvwxyz";
      for (std::int64_t i = 0; i < Power; ++i) {
        remainder *= base;
        fraction.push_back(alphabet[remainder / denominator]);
        remainder %= denominator;
      }
      while (!fraction.empty() && fraction.back() == '0') {
        fraction.pop_back();
      }
    } else {
      const std::uint64_t factor =
          static_cast<std::uint64_t>(Fix<Power, Radix, Length>::scale);
      if (magnitude > std::numeric_limits<std::uint64_t>::max() / factor) {
        fixOverflow();
      }
      whole = fixBaseDigits(magnitude * factor, base);
    }
    if (negative) std::cout << '-';
    std::cout << whole;
    if (!fraction.empty()) std::cout << '.' << fraction;
    std::cout << '\n';
  }
}
)COORD";


  out_ << "struct Record {};\n";

  out_ << "template <class T>\n";
  out_ << "struct Result {\n";
  out_ << "  bool ok;\n";
  out_ << "  T value;\n";
  out_ << "  std::string error;\n";
  out_ << "  static Result success(const T& v) { return Result{true, v, {}}; }\n";
  out_ << "  static Result failure(std::string message) {\n";
  out_ << "    return Result{false, T{}, std::move(message)};\n";
  out_ << "  }\n";
  out_ << "  bool isOk() const { return ok; }\n";
  out_ << "  bool isErr() const { return !ok; }\n";
  out_ << "  T& unwrap() {\n";
  out_ << "    if (!ok) std::abort();\n";
  out_ << "    return value;\n";
  out_ << "  }\n";
  out_ << "  const T& unwrap() const {\n";
  out_ << "    if (!ok) std::abort();\n";
  out_ << "    return value;\n";
  out_ << "  }\n";
  out_ << "  T& expect(const std::string& message) {\n";
  out_ << "    if (!ok) { std::cerr << message << '\\n'; std::abort(); }\n";
  out_ << "    return value;\n";
  out_ << "  }\n";
  out_ << "};\n";
  out_ << "template <class T>\n";
  out_ << "using Expect = Result<T>;\n";
  out_ << "// RAII guard for `@Transaction(tx)`: begin() runs in the constructor,\n";
  out_ << "// commit() disarms and commits on normal completion, and the\n";
  out_ << "// destructor rolls back on every early exit (return, @Result/@Expect\n";
  out_ << "// error bubble). No exceptions and no runtime name lookup.\n";
  out_ << "template <class Tx>\n";
  out_ << "struct TransactionGuard {\n";
  out_ << "  Tx& tx;\n";
  out_ << "  bool active = true;\n";
  out_ << "  explicit TransactionGuard(Tx& value) : tx(value) { tx.begin(); }\n";
  out_ << "  ~TransactionGuard() { if (active) tx.rollback(); }\n";
  out_ << "  TransactionGuard(const TransactionGuard&) = delete;\n";
  out_ << "  TransactionGuard& operator=(const TransactionGuard&) = delete;\n";
  out_ << "  void commit() {\n";
  out_ << "    if (!active) return;\n";
  out_ << "    active = false;\n";
  out_ << "    tx.commit();\n";
  out_ << "  }\n";
  out_ << "};\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "inline std::wstring utf8ToWide(const std::string& text) {\n";
  out_ << "  if (text.empty()) return std::wstring();\n";
  out_ << "  const int size = ::MultiByteToWideChar(\n";
  out_ << "      CP_UTF8, 0, text.data(), static_cast<int>(text.size()),\n";
  out_ << "      nullptr, 0);\n";
  out_ << "  if (size <= 0) return std::wstring();\n";
  out_ << "  std::wstring result(static_cast<std::size_t>(size), L'\\0');\n";
  out_ << "  ::MultiByteToWideChar(CP_UTF8, 0, text.data(),\n";
  out_ << "                        static_cast<int>(text.size()), result.data(),\n";
  out_ << "                        size);\n";
  out_ << "  return result;\n";
  out_ << "}\n";
  out_ << "inline std::string wideToUtf8(const wchar_t* text) {\n";
  out_ << "  if (text == nullptr) return std::string();\n";
  out_ << "  const int size = ::WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr,\n";
  out_ << "                                         0, nullptr, nullptr);\n";
  out_ << "  if (size <= 0) return std::string();\n";
  out_ << "  std::string result(static_cast<std::size_t>(size), '\\0');\n";
  out_ << "  const int written = ::WideCharToMultiByte(\n";
  out_ << "      CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);\n";
  out_ << "  if (written > 0) result.resize(static_cast<std::size_t>(written));\n";
  out_ << "  if (!result.empty() && result.back() == '\\0') result.pop_back();\n";
  out_ << "  return result;\n";
  out_ << "}\n";
  out_ << "#endif\n";
  out_ << "inline void enableUtf8Console() {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  ::SetConsoleOutputCP(CP_UTF8);\n";
  out_ << "  ::SetConsoleCP(CP_UTF8);\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline std::filesystem::path toPath(const std::string& text) {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  return std::filesystem::path(\n";
  out_ << "      std::u8string(reinterpret_cast<const char8_t*>(text.data()),\n";
  out_ << "                    text.size()));\n";
  out_ << "#else\n";
  out_ << "  return std::filesystem::path(text);\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline std::string fromPath(const std::filesystem::path& path) {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  const std::u8string text = path.u8string();\n";
  out_ << "  return std::string(reinterpret_cast<const char*>(text.data()),\n";
  out_ << "                     text.size());\n";
  out_ << "#else\n";
  out_ << "  return path.string();\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline std::string operatingSystem() {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  return \"windows\";\n";
  out_ << "#elif defined(__APPLE__)\n";
  out_ << "  return \"macos\";\n";
  out_ << "#elif defined(__linux__)\n";
  out_ << "  return \"linux\";\n";
  out_ << "#elif defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)\n";
  out_ << "  return \"freebsd\";\n";
  out_ << "#else\n";
  out_ << "  return \"other\";\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline std::string architecture() {\n";
  out_ << "#if defined(_M_X64) || defined(__x86_64__)\n";
  out_ << "  return \"x86_64\";\n";
  out_ << "#elif defined(_M_IX86) || defined(__i386__)\n";
  out_ << "  return \"x86\";\n";
  out_ << "#elif defined(_M_ARM64) || defined(__aarch64__)\n";
  out_ << "  return \"aarch64\";\n";
  out_ << "#elif defined(_M_ARM) || defined(__arm__)\n";
  out_ << "  return \"arm\";\n";
  out_ << "#elif defined(__riscv) && (__riscv_xlen == 64)\n";
  out_ << "  return \"riscv64\";\n";
  out_ << "#else\n";
  out_ << "  return \"unknown\";\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline std::string targetTriple() {\n";
  out_ << "  const std::string arch = architecture();\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "#if defined(_MSC_VER)\n";
  out_ << "  return arch + \"-pc-windows-msvc\";\n";
  out_ << "#else\n";
  out_ << "  return arch + \"-pc-windows-gnu\";\n";
  out_ << "#endif\n";
  out_ << "#elif defined(__APPLE__)\n";
  out_ << "  return arch + \"-apple-darwin\";\n";
  out_ << "#elif defined(__linux__)\n";
  out_ << "  return arch + \"-unknown-linux-gnu\";\n";
  out_ << "#elif defined(__FreeBSD__)\n";
  out_ << "  return arch + \"-unknown-freebsd\";\n";
  out_ << "#else\n";
  out_ << "  return arch + \"-unknown-unknown\";\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline char32_t pathSeparator() {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  return U'\\\\';\n";
  out_ << "#else\n";
  out_ << "  return U'/';\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline std::string lineSeparator() {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  return \"\\r\\n\";\n";
  out_ << "#else\n";
  out_ << "  return \"\\n\";\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline std::string executableSuffix() {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  return \".exe\";\n";
  out_ << "#else\n";
  out_ << "  return \"\";\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline std::string currentDirectory() {\n";
  out_ << "  std::error_code error;\n";
  out_ << "  const std::filesystem::path path = std::filesystem::current_path(error);\n";
  out_ << "  return error ? std::string(\".\") : fromPath(path);\n";
  out_ << "}\n";
  out_ << "inline std::string temporaryDirectory() {\n";
  out_ << "  std::error_code error;\n";
  out_ << "  const std::filesystem::path path =\n";
  out_ << "      std::filesystem::temp_directory_path(error);\n";
  out_ << "  return error ? currentDirectory() : fromPath(path);\n";
  out_ << "}\n";
  out_ << "inline Result<std::string> environment(const std::string& name) {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  const std::wstring wideName = utf8ToWide(name);\n";
  out_ << "  const DWORD size =\n";
  out_ << "      ::GetEnvironmentVariableW(wideName.c_str(), nullptr, 0);\n";
  out_ << "  if (size == 0) {\n";
  out_ << "    return Result<std::string>::failure(\n";
  out_ << "        \"environment variable is not set: \" + name);\n";
  out_ << "  }\n";
  out_ << "  std::wstring value(static_cast<std::size_t>(size), L'\\0');\n";
  out_ << "  ::GetEnvironmentVariableW(wideName.c_str(), value.data(), size);\n";
  out_ << "  if (!value.empty() && value.back() == L'\\0') value.pop_back();\n";
  out_ << "  std::string text;\n";
  out_ << "  const int utf8Size = ::WideCharToMultiByte(\n";
  out_ << "      CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr,\n";
  out_ << "      0, nullptr, nullptr);\n";
  out_ << "  if (utf8Size > 0) {\n";
  out_ << "    text.resize(static_cast<std::size_t>(utf8Size));\n";
  out_ << "    ::WideCharToMultiByte(CP_UTF8, 0, value.data(),\n";
  out_ << "                          static_cast<int>(value.size()), text.data(),\n";
  out_ << "                          utf8Size, nullptr, nullptr);\n";
  out_ << "  }\n";
  out_ << "  return Result<std::string>::success(text);\n";
  out_ << "#else\n";
  out_ << "  const char* value = std::getenv(name.c_str());\n";
  out_ << "  if (value == nullptr) {\n";
  out_ << "    return Result<std::string>::failure(\n";
  out_ << "        \"environment variable is not set: \" + name);\n";
  out_ << "  }\n";
  out_ << "  return Result<std::string>::success(std::string(value));\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline bool setEnvironment(const std::string& name,\n";
  out_ << "                           const std::string& value) {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  return ::SetEnvironmentVariableW(utf8ToWide(name).c_str(),\n";
  out_ << "                                   utf8ToWide(value).c_str()) != 0;\n";
  out_ << "#else\n";
  out_ << "  return ::setenv(name.c_str(), value.c_str(), 1) == 0;\n";
  out_ << "#endif\n";
  out_ << "}\n";
  out_ << "inline std::string homeDirectory() {\n";
  out_ << "#if defined(_WIN32)\n";
  out_ << "  const Result<std::string> profile = environment(\"USERPROFILE\");\n";
  out_ << "  if (profile.ok) return profile.value;\n";
  out_ << "  const Result<std::string> drive = environment(\"HOMEDRIVE\");\n";
  out_ << "  const Result<std::string> home = environment(\"HOMEPATH\");\n";
  out_ << "  if (drive.ok && home.ok) return drive.value + home.value;\n";
  out_ << "#else\n";
  out_ << "  const Result<std::string> home = environment(\"HOME\");\n";
  out_ << "  if (home.ok) return home.value;\n";
  out_ << "#endif\n";
  out_ << "  return currentDirectory();\n";
  out_ << "}\n";
  out_ << "inline std::string pathJoin(const std::string& base,\n";
  out_ << "                           const std::string& child) {\n";
  out_ << "  return fromPath(toPath(base) / toPath(child));\n";
  out_ << "}\n";
  out_ << "inline std::string pathFileName(const std::string& path) {\n";
  out_ << "  return fromPath(toPath(path).filename());\n";
  out_ << "}\n";
  out_ << "inline std::string pathParent(const std::string& path) {\n";
  out_ << "  return fromPath(toPath(path).parent_path());\n";
  out_ << "}\n";
  out_ << "inline std::string pathExtension(const std::string& path) {\n";
  out_ << "  return fromPath(toPath(path).extension());\n";
  out_ << "}\n";
  out_ << "inline bool pathIsAbsolute(const std::string& path) {\n";
  out_ << "  return toPath(path).is_absolute();\n";
  out_ << "}\n";
  out_ << "inline std::string pathNormalize(const std::string& path) {\n";
  out_ << "  return fromPath(toPath(path).lexically_normal());\n";
  out_ << "}\n";
  out_ << "inline bool pathExists(const std::string& path) {\n";
  out_ << "  std::error_code error;\n";
  out_ << "  return std::filesystem::exists(toPath(path), error);\n";
  out_ << "}\n";
  out_ << "inline bool createDirectory(const std::string& path) {\n";
  out_ << "  std::error_code error;\n";
  out_ << "  std::filesystem::create_directory(toPath(path), error);\n";
  out_ << "  return !error;\n";
  out_ << "}\n";
  out_ << "inline bool createDirectories(const std::string& path) {\n";
  out_ << "  std::error_code error;\n";
  out_ << "  std::filesystem::create_directories(toPath(path), error);\n";
  out_ << "  return !error;\n";
  out_ << "}\n";
  out_ << "inline bool deleteDirectory(const std::string& path) {\n";
  out_ << "  std::error_code error;\n";
  out_ << "  return std::filesystem::remove(toPath(path), error) && !error;\n";
  out_ << "}\n";
  out_ << "inline Result<std::deque<std::string>> listDirectory(\n";
  out_ << "    const std::string& path) {\n";
  out_ << "  std::error_code error;\n";
  out_ << "  std::filesystem::directory_iterator iterator(toPath(path), error);\n";
  out_ << "  if (error) {\n";
  out_ << "    return Result<std::deque<std::string>>::failure(error.message());\n";
  out_ << "  }\n";
  out_ << "  std::deque<std::string> entries;\n";
  out_ << "  const std::filesystem::directory_iterator end;\n";
  out_ << "  while (iterator != end) {\n";
  out_ << "    entries.push_back(fromPath(iterator->path().filename()));\n";
  out_ << "    iterator.increment(error);\n";
  out_ << "    if (error) {\n";
  out_ << "      return Result<std::deque<std::string>>::failure(error.message());\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  std::sort(entries.begin(), entries.end());\n";
  out_ << "  return Result<std::deque<std::string>>::success(entries);\n";
  out_ << "}\n";
  out_ << "inline Result<std::string> readFile(const std::string& path) {\n";
  out_ << "  std::ifstream file(toPath(path), std::ios::binary);\n";
  out_ << "  if (!file) {\n";
  out_ << "    return Result<std::string>::failure(\"cannot read file: \" + path);\n";
  out_ << "  }\n";
  out_ << "  std::string content((std::istreambuf_iterator<char>(file)),\n";
  out_ << "                      std::istreambuf_iterator<char>());\n";
  out_ << "  return Result<std::string>::success(content);\n";
  out_ << "}\n";
  out_ << "inline Result<std::int64_t> writeFile(const std::string& path,\n";
  out_ << "                                       const std::string& content) {\n";
  out_ << "  std::ofstream file(toPath(path), std::ios::binary);\n";
  out_ << "  if (!file) {\n";
  out_ << "    return Result<std::int64_t>::failure(\"cannot write file: \" + path);\n";
  out_ << "  }\n";
  out_ << "  file << content;\n";
  out_ << "  if (!file) {\n";
  out_ << "    return Result<std::int64_t>::failure(\"cannot write file: \" + path);\n";
  out_ << "  }\n";
  out_ << "  return Result<std::int64_t>::success(1);\n";
  out_ << "}\n";
  out_ << "inline bool fileExists(const std::string& path) {\n";
  out_ << "  std::error_code error;\n";
  out_ << "  return std::filesystem::is_regular_file(toPath(path), error);\n";
  out_ << "}\n";
  out_ << "inline bool deleteFile(const std::string& path) {\n";
  out_ << "  std::error_code error;\n";
  out_ << "  return std::filesystem::remove(toPath(path), error) && !error;\n";
  out_ << "}\n";
  out_ << "inline std::int64_t timeMillis() {\n";
  out_ << "  return std::chrono::duration_cast<std::chrono::milliseconds>(\n";
  out_ << "             std::chrono::system_clock::now().time_since_epoch())\n";
  out_ << "      .count();\n";
  out_ << "}\n";
  out_ << "inline void sleepMillis(std::int64_t ms) {\n";
  out_ << "  std::this_thread::sleep_for(std::chrono::milliseconds(ms));\n";
  out_ << "}\n";
  out_ << R"COORD(
// Non-generic complex value type: two components, no heap and no boxing.
// The component is `double` for the default `complex` and a canonical
// `coord_rt::Fix` shape for `@Power` complexes. Storage members are named
// re/im because `real()`/`imaginary()` are the language methods.
template <class T>
struct ComplexMath {
  static double toDouble(const T& value) { return static_cast<double>(value); }
  static T fromDouble(double value) { return static_cast<T>(value); }
};
template <std::int64_t P, std::int64_t R, int L>
struct ComplexMath<Fix<P, R, L>> {
  static double toDouble(const Fix<P, R, L>& value) { return value.toFloat(); }
  static Fix<P, R, L> fromDouble(double value) {
    return Fix<P, R, L>::fromDouble(value);
  }
};
template <class T>
struct Complex {
  T re{};
  T im{};
  Complex() = default;
  Complex(T realValue, T imaginaryValue) : re(realValue), im(imaginaryValue) {}
  template <class U>
  Complex(const Complex<U>& other)
      : re(static_cast<T>(other.re)), im(static_cast<T>(other.im)) {}
  T real() const { return re; }
  T imaginary() const { return im; }
  Complex conjugate() const { return Complex(re, -im); }
  Complex negative() const { return Complex(-re, -im); }
  T absolute() const {
    return ComplexMath<T>::fromDouble(
        std::hypot(ComplexMath<T>::toDouble(re),
                   ComplexMath<T>::toDouble(im)));
  }
  T magnitude() const { return absolute(); }
  Complex normalize() const {
    const double r = ComplexMath<T>::toDouble(re);
    const double i = ComplexMath<T>::toDouble(im);
    if (r == 0.0 && i == 0.0) {
      std::cerr << "complex normalize of zero vector\n";
      std::abort();
    }
    const double length = std::hypot(r, i);
    return Complex(ComplexMath<T>::fromDouble(r / length),
                   ComplexMath<T>::fromDouble(i / length));
  }
  Complex& operator+=(const Complex& other) {
    re = re + other.re;
    im = im + other.im;
    return *this;
  }
  Complex& operator-=(const Complex& other) {
    re = re - other.re;
    im = im - other.im;
    return *this;
  }
  Complex& operator*=(const Complex& other) {
    const T nextReal = re * other.re - im * other.im;
    const T nextImaginary = re * other.im + im * other.re;
    re = nextReal;
    im = nextImaginary;
    return *this;
  }
  Complex& operator/=(const Complex& other) {
    const T denominator = other.re * other.re + other.im * other.im;
    if (denominator == T{}) {
      std::cerr << "complex division by zero\n";
      std::abort();
    }
    const T nextReal = (re * other.re + im * other.im) / denominator;
    const T nextImaginary = (im * other.re - re * other.im) / denominator;
    re = nextReal;
    im = nextImaginary;
    return *this;
  }
};
template <class T>
Complex<T> operator+(const Complex<T>& a, const Complex<T>& b) {
  return Complex<T>(a.re + b.re, a.im + b.im);
}
template <class T>
Complex<T> operator-(const Complex<T>& a, const Complex<T>& b) {
  return Complex<T>(a.re - b.re, a.im - b.im);
}
template <class T>
Complex<T> operator*(const Complex<T>& a, const Complex<T>& b) {
  return Complex<T>(a.re * b.re - a.im * b.im,
                    a.re * b.im + a.im * b.re);
}
template <class T>
Complex<T> operator/(const Complex<T>& a, const Complex<T>& b) {
  const T denominator = b.re * b.re + b.im * b.im;
  if (denominator == T{}) {
    std::cerr << "complex division by zero\n";
    std::abort();
  }
  return Complex<T>((a.re * b.re + a.im * b.im) / denominator,
                    (a.im * b.re - a.re * b.im) / denominator);
}
template <class T>
bool operator==(const Complex<T>& a, const Complex<T>& b) {
  return a.re == b.re && a.im == b.im;
}
template <class T>
bool operator!=(const Complex<T>& a, const Complex<T>& b) {
  return !(a == b);
}
template <class T>
Complex<T> operator-(const Complex<T>& value) {
  return value.negative();
}
template <class T>
Complex<T> operator+(const Complex<T>& value) {
  return value;
}
template <class T>
Complex<T> operator+(const Complex<T>& a, std::int64_t b) {
  return Complex<T>(a.re + T(b), a.im);
}
template <class T>
Complex<T> operator+(std::int64_t a, const Complex<T>& b) {
  return Complex<T>(T(a) + b.re, b.im);
}
template <class T>
Complex<T> operator-(const Complex<T>& a, std::int64_t b) {
  return Complex<T>(a.re - T(b), a.im);
}
template <class T>
Complex<T> operator-(std::int64_t a, const Complex<T>& b) {
  return Complex<T>(T(a) - b.re, -b.im);
}
template <class T>
Complex<T> operator*(const Complex<T>& a, std::int64_t b) {
  return Complex<T>(a.re * T(b), a.im * T(b));
}
template <class T>
Complex<T> operator*(std::int64_t a, const Complex<T>& b) {
  return b * a;
}
template <class T>
Complex<T> operator/(const Complex<T>& a, std::int64_t b) {
  const T divisor = T(b);
  return Complex<T>(a.re / divisor, a.im / divisor);
}
template <class T>
Complex<T> operator/(std::int64_t a, const Complex<T>& b) {
  return Complex<T>(T(a), T{}) / b;
}
template <class T>
Complex<T> operator+(const Complex<T>& a, double b) {
  return Complex<T>(a.re + T(b), a.im);
}
template <class T>
Complex<T> operator+(double a, const Complex<T>& b) {
  return Complex<T>(T(a) + b.re, b.im);
}
template <class T>
Complex<T> operator-(const Complex<T>& a, double b) {
  return Complex<T>(a.re - T(b), a.im);
}
template <class T>
Complex<T> operator-(double a, const Complex<T>& b) {
  return Complex<T>(T(a) - b.re, -b.im);
}
template <class T>
Complex<T> operator*(const Complex<T>& a, double b) {
  return Complex<T>(a.re * T(b), a.im * T(b));
}
template <class T>
Complex<T> operator*(double a, const Complex<T>& b) {
  return b * a;
}
template <class T>
Complex<T> operator/(const Complex<T>& a, double b) {
  const T divisor = T(b);
  return Complex<T>(a.re / divisor, a.im / divisor);
}
template <class T>
Complex<T> operator/(double a, const Complex<T>& b) {
  return Complex<T>(T(a), T{}) / b;
}
// A fix-component complex can meet a fix scalar. The literal already carries
// the target shape (fromRaw), so the scalar operand has exactly type T. The
// double overloads cover the default float component; this family is disabled
// for it to avoid an ambiguous overload.
template <class T, std::enable_if_t<!std::is_same_v<T, double>, int> = 0>
Complex<T> operator+(const Complex<T>& a, const T& b) {
  return Complex<T>(a.re + b, a.im);
}
template <class T, std::enable_if_t<!std::is_same_v<T, double>, int> = 0>
Complex<T> operator+(const T& a, const Complex<T>& b) {
  return Complex<T>(a + b.re, b.im);
}
template <class T, std::enable_if_t<!std::is_same_v<T, double>, int> = 0>
Complex<T> operator-(const Complex<T>& a, const T& b) {
  return Complex<T>(a.re - b, a.im);
}
template <class T, std::enable_if_t<!std::is_same_v<T, double>, int> = 0>
Complex<T> operator-(const T& a, const Complex<T>& b) {
  return Complex<T>(a - b.re, -b.im);
}
template <class T, std::enable_if_t<!std::is_same_v<T, double>, int> = 0>
Complex<T> operator*(const Complex<T>& a, const T& b) {
  return Complex<T>(a.re * b, a.im * b);
}
template <class T, std::enable_if_t<!std::is_same_v<T, double>, int> = 0>
Complex<T> operator*(const T& a, const Complex<T>& b) {
  return b * a;
}
template <class T, std::enable_if_t<!std::is_same_v<T, double>, int> = 0>
Complex<T> operator/(const Complex<T>& a, const T& b) {
  return Complex<T>(a.re / b, a.im / b);
}
template <class T, std::enable_if_t<!std::is_same_v<T, double>, int> = 0>
Complex<T> operator/(const T& a, const Complex<T>& b) {
  return Complex<T>(a, T{}) / b;
}
)COORD";
  out_ << "}  // namespace coord_rt\n\n";
  emitNativeBridgeDeclarations();
  out_ << "namespace coord_program {\n\n";
  out_ << "namespace coord_meta {\n";
  out_ << "inline bool hasAnnotation(const std::string& declaration,\n";
  out_ << "                          const std::string& annotation);\n";
  out_ << "inline std::string annotationValue(\n";
  out_ << "    const std::string& declaration,\n";
  out_ << "    const std::string& annotation);\n";
  out_ << "int runtimeFieldCount(const std::string& declaration);\n";
  out_ << "std::string runtimeFieldName(const std::string& declaration,\n";
  out_ << "                              int index);\n";
  out_ << "std::string runtimeFieldType(const std::string& declaration,\n";
  out_ << "                              int index);\n";
  out_ << "int runtimeMethodCount(const std::string& declaration);\n";
  out_ << "std::string runtimeMethodName(const std::string& declaration,\n";
  out_ << "                               int index);\n";
  out_ << "std::string runtimeMethodType(const std::string& declaration,\n";
  out_ << "                               int index);\n";
  out_ << "std::string runtimeBase(const std::string& declaration);\n";
  out_ << "bool runtimeHasMember(const std::string& declaration,\n";
  out_ << "                      const std::string& member);\n";
  out_ << "}  // namespace coord_meta\n\n";
}

void CppEmitter::emitParams(const std::vector<Param>& params) {
  out_ << '(';
  for (std::size_t i = 0; i < params.size(); ++i) {
    if (i != 0) {
      out_ << ", ";
    }
    const bool smart =
        params[i].isUnique || params[i].isShare || params[i].isWeak;
    if (smart) {
      out_ << smartPointerOpen(params[i].isUnique, params[i].isShare,
                               params[i].isWeak);
    }
    if (params[i].type != nullptr &&
        params[i].type->kind == TypeExprKind::Named) {
      emitStorageType(params[i].type.get(), false,
                      params[i].type->numericLength);
    } else {
      emitType(params[i].type.get());
    }
    if (smart) {
      out_ << '>';
    }
    if (!params[i].name.empty()) {
      out_ << ' ' << sanitize(params[i].name);
    }
  }
  out_ << ')';
}

void CppEmitter::emitClass(const Decl& decl) {
  if (decl.isNative) {
    emitNativeClass(decl);
    return;
  }
  const Decl* previousClass = currentClassDecl_;
  currentClassDecl_ = &decl;
  emitAnnotations(decl.annotations);
  emitInheritedAnnotations(decl);
  if (!decl.generics.empty()) {
    out_ << "template <";
    for (std::size_t i = 0; i < decl.generics.size(); ++i) {
      if (i != 0) {
        out_ << ", ";
      }
      out_ << "typename " << sanitize(decl.generics[i].name);
    }
    out_ << ">\n";
  }

  bool polymorphic = !decl.interfaces.empty();
  currentBase_.clear();
  if (decl.base != nullptr) {
    const std::string base = typeToString(decl.base.get());
    if (base != "class" && base != "void") {
      currentBase_ = base;
    }
  }
  for (const auto& member : decl.members) {
    if (member->kind == DeclKind::Method && member->isVirtual) {
      polymorphic = true;
    }
  }

  out_ << "class " << sanitize(decl.name);
  if (decl.isFinal) {
    out_ << " final";
  }
  bool firstBase = true;
  if (decl.base != nullptr) {
    const std::string base = typeToString(decl.base.get());
    if (base != "class" && base != "void") {
      out_ << " : public " << base;
      firstBase = false;
    }
  }
  for (const auto& iface : decl.interfaces) {
    out_ << (firstBase ? " : public " : ", public ")
         << typeToString(iface.get());
    firstBase = false;
  }
  out_ << " {\n";
  depth_ = 1;

  fields_.clear();
  for (const auto& member : decl.members) {
    if (member->kind == DeclKind::Field) {
      fields_.insert(member->name);
    }
  }

  Access currentAccess = Access::Private;
  for (const auto& member : decl.members) {
    indent();
    emitAnnotations(member->annotations);
    emitInheritedAnnotations(*member);
    const Access memberAccess =
        member->access == Access::Default ? Access::Private : member->access;
    if (memberAccess != currentAccess) {
      out_ << accessName(memberAccess) << ":\n";
      currentAccess = memberAccess;
    }

    if (member->kind == DeclKind::Field) {
      indent();
      const bool smart =
          member->isUnique || member->isShare || member->isWeak;
      if (smart) {
        out_ << smartPointerOpen(member->isUnique, member->isShare,
                                 member->isWeak);
        emitStorageType(member->type.get(), member->isUnsigned,
                        member->length);
        out_ << '>';
      } else {
        emitStorageType(member->type.get(), member->isUnsigned,
                        member->length);
      }
      out_ << ' ' << sanitize(member->name);
      if (member->init) {
        out_ << " = ";
        emitInitializer(member->init.get(), member->radix);
      } else {
        bool optional = false;
        for (const AnnotationUse& use : member->annotations) {
          if (use.name == "Optional") {
            optional = true;
          }
        }
        if (optional && member->type != nullptr &&
            member->type->resolved != nullptr &&
            member->type->resolved->kind == TypeKind::Pointer) {
          out_ << " = nullptr";
        } else {
          out_ << "{}";
        }
      }
      out_ << ";\n";
      continue;
    }

    if (member->kind == DeclKind::Constructor) {
      indent();
      out_ << sanitize(member->name);
      emitParams(member->params);
      if (!member->initializers.empty()) {
        out_ << " : ";
        for (std::size_t i = 0; i < member->initializers.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          const Initializer& initializer = member->initializers[i];
          if (initializer.kind == Initializer::Kind::Super) {
            out_ << currentBase_;
          } else {
            out_ << sanitize(initializer.name);
          }
          out_ << '(';
          for (std::size_t j = 0; j < initializer.args.size(); ++j) {
            if (j != 0) {
              out_ << ", ";
            }
            const Decl* field =
                initializer.kind == Initializer::Kind::Field
                    ? fieldOf(currentClassDecl_, initializer.name)
                    : nullptr;
            if (field != nullptr && (field->isUnique || field->isShare) &&
                initializer.args[j]->kind == ExprKind::Call &&
                initializer.args[j]->lhs != nullptr &&
                initializer.args[j]->lhs->kind == ExprKind::Name) {
              out_ << (field->isUnique ? "std::make_unique<"
                                       : "coord_rt::makeShared<")
                   << sanitize(initializer.args[j]->lhs->name) << ">(";
              for (std::size_t k = 0;
                   k < initializer.args[j]->args.size(); ++k) {
                if (k != 0) {
                  out_ << ", ";
                }
                emitExpr(initializer.args[j]->args[k].get());
              }
              out_ << ')';
            } else {
              emitExpr(initializer.args[j].get());
            }
          }
          out_ << ')';
        }
      }
      out_ << " {\n";
      for (const Initializer& initializer : member->initializers) {
        if (initializer.kind != Initializer::Kind::Field ||
            initializer.args.size() != 1) {
          continue;
        }
        const Decl* field = fieldOf(currentClassDecl_, initializer.name);
        if (field == nullptr || !field->isShare) {
          continue;
        }
        indent();
        out_ << "coord_rt::recordShareEdge(this, ";
        if (initializer.args[0]->kind == ExprKind::NullLit) {
          out_ << "nullptr";
        } else {
          out_ << "coord_rt::shareObjectAddress(";
          emitExpr(initializer.args[0].get());
          out_ << ')';
        }
        out_ << ");\n";
      }
      depth_ = 2;
      locals_.clear();
      locals_.emplace_back();
      for (const Param& param : member->params) {
        locals_.back().insert(param.name);
      }
      emitBlock(member->body.get());
      locals_.pop_back();
      depth_ = 1;
      indent();
      out_ << "}\n";
      continue;
    }

    if (member->kind == DeclKind::Destructor) {
      indent();
      const std::string virtualPrefix = polymorphic ? "virtual " : "";
      if (member->synthesizedDestructor) {
        out_ << "// synthesized destructor: ";
        if (member->destroyOrder.empty()) {
          out_ << "no members to destroy.\n";
        } else {
          out_ << "reverse declaration order:";
          for (const Decl* field : member->destroyOrder) {
            out_ << ' ' << (field != nullptr ? field->name : "?");
          }
          out_ << " (then the base class).\n";
        }
        indent();
        if (decl.isProxy && proxyRuntime(&decl)) {
          out_ << virtualPrefix << "~" << sanitize(decl.name) << "() {\n";
          depth_ = 2;
          line("coord_rt::proxyRelease<" + sanitize(decl.proxyHandler) +
               ">((const void*)this);");
          depth_ = 1;
          indent();
          out_ << "}\n";
        } else {
          out_ << virtualPrefix << "~" << sanitize(decl.name)
               << "() = default;\n";
        }
      } else {
        out_ << virtualPrefix << "~" << sanitize(decl.name) << "() {\n";
        depth_ = 2;
        emitBlock(member->body.get());
        if (decl.isProxy && proxyRuntime(&decl)) {
          line("coord_rt::proxyRelease<" + sanitize(decl.proxyHandler) +
               ">((const void*)this);");
        }
        depth_ = 1;
        indent();
        out_ << "}\n";
      }
      continue;
    }

    if (member->kind == DeclKind::Method) {
      indent();
      if (member->isStatic) {
        out_ << "static ";
      } else if (member->isVirtual) {
        out_ << "virtual ";
      }
      emitReturnType(*member);
      out_ << ' ' << sanitize(member->name);
      emitParams(member->params);
      if (member->isConstMethod) {
        out_ << " const";
      }
      if (member->isOverride) {
        out_ << " override";
      }
      if (member->isFinal) {
        out_ << " final";
      }
      if (member->body) {
        out_ << " {\n";
        depth_ = 2;
        const Decl* previousCallable = currentCallable_;
        currentCallable_ = member.get();
        const bool previousResult = currentResult_;
        const std::string previousReturnType = currentReturnType_;
        currentResult_ = member->isResult || member->isExpect;
        currentReturnType_ = typeToString(member->type.get());
        locals_.clear();
        locals_.emplace_back();
        for (const Param& param : member->params) {
          locals_.back().insert(param.name);
        }
        if (decl.isProxy) {
          const Decl* handler = nullptr;
          for (const auto& candidate : module_.decls) {
            if ((candidate->kind == DeclKind::Class ||
                 candidate->kind == DeclKind::Annotation) &&
                candidate->name == decl.proxyHandler) {
              handler = candidate.get();
              break;
            }
          }
          if (handler != nullptr) {
            for (const auto& handlerMethod : handler->members) {
              if (handlerMethod->kind != DeclKind::Method) {
                continue;
              }
              if (handler->kind == DeclKind::Class &&
                  !handlerMethod->isStatic) {
                continue;
              }
              bool isCallTrap = false;
              for (const AnnotationUse& use :
                   handlerMethod->annotations) {
                if (use.name == "Call") {
                  isCallTrap = true;
                }
              }
              if (isCallTrap) {
                std::string call = trapCallName(handler, *handlerMethod) + "(";
                if (handlerMethod->params.size() == 1) {
                  call += "\"" + escapeString(member->name) + "\"";
                }
                call += ");";
                line(call);
                break;
              }
            }
          }
        }
        emitBlock(member->body.get());
        currentResult_ = previousResult;
        currentReturnType_ = previousReturnType;
        currentCallable_ = previousCallable;
        locals_.pop_back();
        depth_ = 1;
        indent();
        out_ << "}\n";
      } else {
        out_ << " = 0;\n";
      }
    }
  }

  if (decl.copyKind == Decl::CopyKind::Deep) {
    depth_ = 1;
    out_ << "  " << sanitize(decl.name) << "(const " << sanitize(decl.name)
         << "& __other)";
    if (decl.base != nullptr && decl.base->name != "class") {
      out_ << " : " << typeToString(decl.base.get()) << "(__other)";
    }
    out_ << " {\n";
    const auto emitFieldCopy = [&](const DeclPtr& member) {
      if (member->kind != DeclKind::Field || member->isShare) {
        return;
      }
      const std::string name = sanitize(member->name);
      out_ << "    " << name << " = ";
      if (member->isUnique) {
        const std::string pointee =
            member->type != nullptr && member->type->resolved != nullptr
                ? sanitize(member->type->resolved->name)
                : "void";
        out_ << "__other." << name << " ? std::make_unique<" << pointee
             << ">(*__other." << name << ") : nullptr";
      } else {
        out_ << "__other." << name;
      }
      out_ << ";\n";
    };
    for (const auto& member : decl.members) {
      emitFieldCopy(member);
    }
    out_ << "  }\n";
    out_ << "  " << sanitize(decl.name) << "& operator=(const "
         << sanitize(decl.name) << "& __other) {\n";
    out_ << "    if (this == &__other) return *this;\n";
    if (decl.base != nullptr && decl.base->name != "class") {
      out_ << "    " << typeToString(decl.base.get())
           << "::operator=(__other);\n";
    }
    for (const auto& member : decl.members) {
      emitFieldCopy(member);
    }
    out_ << "    return *this;\n  }\n";
    depth_ = 0;
  }

  depth_ = 0;
  out_ << "};\n\n";
  currentClassDecl_ = previousClass;
}

void CppEmitter::emitEnum(const Decl& decl) {
  emitAnnotations(decl.annotations);
  emitInheritedAnnotations(decl);
  const bool hasBehavior = !decl.members.empty() || !decl.interfaces.empty();
  if (!hasBehavior) {
    out_ << "enum class " << sanitize(decl.name) << " : std::int64_t {\n";
    depth_ = 1;
    for (const EnumVariant& variant : decl.variants) {
      line(sanitize(variant.name) + " = " +
           std::to_string(variant.resolvedValue) + ",");
    }
    depth_ = 0;
    out_ << "};\n\n";
    return;
  }

  // Enums with methods/interfaces are a same-layout wrapper: one 64-bit value,
  // static variant constants, methods and (optionally) an interface vtable.
  out_ << "class " << sanitize(decl.name);
  for (std::size_t i = 0; i < decl.interfaces.size(); ++i) {
    out_ << (i == 0 ? " : public " : ", public ")
         << typeToString(decl.interfaces[i].get());
  }
  out_ << " {\npublic:\n";
  out_ << "  enum class Raw : std::int64_t {\n";
  for (const EnumVariant& variant : decl.variants) {
    out_ << "    " << sanitize(variant.name) << " = "
         << variant.resolvedValue << ",\n";
  }
  out_ << "  };\n";
  out_ << "  Raw value_;\n";
  out_ << "  constexpr " << sanitize(decl.name)
       << "(Raw value) : value_(value) {}\n";
  for (const EnumVariant& variant : decl.variants) {
    out_ << "  static const " << sanitize(decl.name) << ' '
         << sanitize(variant.name) << ";\n";
  }
  out_ << "  std::int64_t raw() const {\n"
       << "    return static_cast<std::int64_t>(value_);\n"
       << "  }\n";
  out_ << "  operator std::int64_t() const { return raw(); }\n";
  if (!decl.interfaces.empty()) {
    out_ << "  virtual ~" << sanitize(decl.name) << "() = default;\n";
  }

  fields_.clear();
  currentBase_.clear();
  for (const auto& member : decl.members) {
    if (member->kind != DeclKind::Method) {
      continue;
    }
    depth_ = 1;
    indent();
    if (member->isVirtual || !decl.interfaces.empty()) {
      out_ << "virtual ";
    }
    emitReturnType(*member);
    out_ << ' ' << sanitize(member->name);
    emitParams(member->params);
    if (member->isConstMethod) {
      out_ << " const";
    }
    if (member->isOverride) {
      out_ << " override";
    }
    if (member->isFinal) {
      out_ << " final";
    }
    if (member->body) {
      out_ << " {\n";
      depth_ = 2;
      const Decl* previousCallable = currentCallable_;
      currentCallable_ = member.get();
      const bool previousResult = currentResult_;
      const std::string previousReturnType = currentReturnType_;
      currentResult_ = member->isResult || member->isExpect;
      currentReturnType_ = typeToString(member->type.get());
      locals_.clear();
      locals_.emplace_back();
      for (const Param& param : member->params) {
        locals_.back().insert(param.name);
      }
      emitBlock(member->body.get());
      currentResult_ = previousResult;
      currentReturnType_ = previousReturnType;
      currentCallable_ = previousCallable;
      locals_.pop_back();
      depth_ = 1;
      indent();
      out_ << "}\n";
    } else {
      out_ << " = 0;\n";
    }
  }
  depth_ = 0;
  out_ << "};\n";

  for (const EnumVariant& variant : decl.variants) {
    out_ << "inline const " << sanitize(decl.name) << ' '
         << sanitize(decl.name) << "::" << sanitize(variant.name) << "{"
         << sanitize(decl.name) << "::Raw::" << sanitize(variant.name)
         << "};\n";
  }
  out_ << '\n';
}

void CppEmitter::emitInterface(const Decl& decl) {
  emitAnnotations(decl.annotations);
  emitInheritedAnnotations(decl);
  out_ << "class " << sanitize(decl.name) << " {\npublic:\n";
  depth_ = 1;
  indent();
  out_ << "virtual ~" << sanitize(decl.name) << "() = default;\n";
  locals_.clear();
  for (const auto& member : decl.members) {
    if (member->kind != DeclKind::Method) {
      continue;
    }
    indent();
    emitAnnotations(member->annotations);
    emitInheritedAnnotations(*member);
    out_ << "virtual ";
    emitReturnType(*member);
    out_ << ' ' << sanitize(member->name);
    emitParams(member->params);
    if (member->isConstMethod) {
      out_ << " const";
    }
    if (member->body) {
      out_ << " {\n";
      depth_ = 2;
      const bool previousResult = currentResult_;
      const std::string previousReturnType = currentReturnType_;
      currentResult_ = member->isResult || member->isExpect;
      currentReturnType_ = typeToString(member->type.get());
      locals_.emplace_back();
      for (const Param& param : member->params) {
        locals_.back().insert(param.name);
      }
      emitBlock(member->body.get());
      currentResult_ = previousResult;
      currentReturnType_ = previousReturnType;
      locals_.pop_back();
      depth_ = 1;
      indent();
      out_ << "}\n";
    } else {
      out_ << " = 0;\n";
    }
  }
  depth_ = 0;
  out_ << "};\n\n";
}

void CppEmitter::emitNativeFunction(const Decl& decl) {
  const std::size_t index = native::nativeIndexOf(nativeDecls_, &decl);
  const std::string symbol = native::bridgeFunctionSymbol(index, decl);
  const Type* returnType =
      decl.type != nullptr ? decl.type->resolved : nullptr;
  const bool returnsVoid =
      returnType == nullptr || returnType->name == "void";
  const bool returnsString =
      returnType != nullptr && returnType->kind == TypeKind::String;
  emitReturnType(decl);
  out_ << ' ' << sanitize(decl.name);
  emitParams(decl.params);
  out_ << " {\n";
  const auto emitArguments = [&]() {
    for (std::size_t i = 0; i < decl.params.size(); ++i) {
      if (i != 0) {
        out_ << ", ";
      }
      const Param& param = decl.params[i];
      out_ << sanitize(param.name);
      if (param.type != nullptr && param.type->resolved != nullptr &&
          param.type->resolved->kind == TypeKind::String) {
        out_ << ".c_str()";
      }
    }
  };
  if (returnsString) {
    out_ << "  const char* __native_result = " << symbol << '(';
    emitArguments();
    out_ << ");\n";
    out_ << "  if (__native_result == nullptr) return std::string();\n";
    out_ << "  return std::string(__native_result);\n";
  } else if (returnsVoid) {
    out_ << "  " << symbol << '(';
    emitArguments();
    out_ << ");\n";
  } else {
    out_ << "  return " << symbol << '(';
    emitArguments();
    out_ << ");\n";
  }
  out_ << "}\n";
}

namespace {

/// Renders the bridge ABI argument list of a native callable.
void emitAbiArgumentTypes(std::ostream& out, const std::vector<Param>& params,
                          bool withHandle) {
  out << '(';
  bool first = true;
  if (withHandle) {
    out << "void*";
    first = false;
  }
  for (const Param& param : params) {
    if (!first) {
      out << ", ";
    }
    first = false;
    const Type* type =
        param.type != nullptr ? param.type->resolved : nullptr;
    out << native::abiType(type,
                           param.type != nullptr ? param.type->numericLength
                                                 : 0);
  }
  out << ')';
}

}  // namespace

void CppEmitter::emitNativeBridgeDeclarations() {
  if (nativeDecls_.empty()) {
    return;
  }
  out_ << "// Native bridge ABI generated by coorc; the definitions live in\n";
  out_ << "// the separate bridge translation unit compiled with the project\n";
  out_ << "// [toolchain] cxx.\n";
  out_ << "extern \"C\" {\n";
  for (std::size_t index = 0; index < nativeDecls_.size(); ++index) {
    const Decl& decl = *nativeDecls_[index];
    if (decl.kind == DeclKind::Function) {
      const Type* returnType =
          decl.type != nullptr ? decl.type->resolved : nullptr;
      out_ << native::abiType(returnType, decl.length) << ' '
           << native::bridgeFunctionSymbol(index, decl);
      emitAbiArgumentTypes(out_, decl.params, false);
      out_ << ";\n";
      continue;
    }
    for (std::size_t memberIndex = 0; memberIndex < decl.members.size();
         ++memberIndex) {
      const Decl& member = *decl.members[memberIndex];
      if (member.kind == DeclKind::Constructor) {
        out_ << "void* "
             << native::bridgeConstructorSymbol(index, decl, memberIndex);
        emitAbiArgumentTypes(out_, member.params, false);
        out_ << ";\n";
      }
    }
    out_ << "void " << native::bridgeDestructorSymbol(index, decl)
         << "(void*);\n";
    for (std::size_t memberIndex = 0; memberIndex < decl.members.size();
         ++memberIndex) {
      const Decl& member = *decl.members[memberIndex];
      if (member.kind != DeclKind::Method) {
        continue;
      }
      const Type* returnType =
          member.type != nullptr ? member.type->resolved : nullptr;
      out_ << native::abiType(returnType, member.length) << ' '
           << native::bridgeMethodSymbol(index, decl, memberIndex, member);
      emitAbiArgumentTypes(out_, member.params, true);
      out_ << ";\n";
    }
  }
  out_ << "}  // extern \"C\"\n\n";
}

void CppEmitter::emitNativeClass(const Decl& decl) {
  const std::size_t classIndex = native::nativeIndexOf(nativeDecls_, &decl);
  const std::string name = sanitize(decl.name);
  const std::string destructor =
      native::bridgeDestructorSymbol(classIndex, decl);
  const auto emitCallArguments = [&](const Decl& callable) {
    for (std::size_t i = 0; i < callable.params.size(); ++i) {
      if (i != 0) {
        out_ << ", ";
      }
      const Param& param = callable.params[i];
      out_ << sanitize(param.name);
      if (param.type != nullptr && param.type->resolved != nullptr &&
          param.type->resolved->kind == TypeKind::String) {
        out_ << ".c_str()";
      }
    }
  };

  out_ << "class " << name << " {\n";
  out_ << " public:\n";
  bool sawConstructor = false;
  for (std::size_t memberIndex = 0; memberIndex < decl.members.size();
       ++memberIndex) {
    const Decl& member = *decl.members[memberIndex];
    if (member.kind != DeclKind::Constructor) {
      continue;
    }
    sawConstructor = true;
    out_ << "  " << name;
    emitParams(member.params);
    out_ << " : __handle("
         << native::bridgeConstructorSymbol(classIndex, decl, memberIndex)
         << '(';
    emitCallArguments(member);
    out_ << ")) {}\n";
  }
  if (!sawConstructor) {
    out_ << "  " << name << "() = delete;\n";
  }
  out_ << "  ~" << name << "() {\n";
  out_ << "    if (__handle != nullptr) {\n";
  out_ << "      " << destructor << "(__handle);\n";
  out_ << "    }\n";
  out_ << "  }\n";
  out_ << "  " << name << '(' << name
       << "&& __other) noexcept : __handle(__other.__handle) {\n";
  out_ << "    __other.__handle = nullptr;\n";
  out_ << "  }\n";
  out_ << "  " << name << "& operator=(" << name
       << "&& __other) noexcept {\n";
  out_ << "    if (this != &__other) {\n";
  out_ << "      if (__handle != nullptr) {\n";
  out_ << "        " << destructor << "(__handle);\n";
  out_ << "      }\n";
  out_ << "      __handle = __other.__handle;\n";
  out_ << "      __other.__handle = nullptr;\n";
  out_ << "    }\n";
  out_ << "    return *this;\n";
  out_ << "  }\n";
  out_ << "  " << name << "(const " << name << "&) = delete;\n";
  out_ << "  " << name << "& operator=(const " << name << "&) = delete;\n";

  for (std::size_t memberIndex = 0; memberIndex < decl.members.size();
       ++memberIndex) {
    const Decl& member = *decl.members[memberIndex];
    if (member.kind != DeclKind::Method) {
      continue;
    }
    const Type* returnType = member.resolvedType;
    const bool returnsVoid =
        returnType == nullptr || returnType->name == "void";
    const bool returnsString =
        returnType != nullptr && returnType->kind == TypeKind::String;
    const std::string symbol = native::bridgeMethodSymbol(
        classIndex, decl, memberIndex, member);
    out_ << "  ";
    emitReturnType(member);
    out_ << ' ' << sanitize(member.name);
    emitParams(member.params);
    if (member.isConstMethod) {
      out_ << " const";
    }
    out_ << " {\n";
    if (returnsString) {
      out_ << "    const char* __native_result = " << symbol
           << "(__handle";
      if (!member.params.empty()) {
        out_ << ", ";
      }
      emitCallArguments(member);
      out_ << ");\n";
      out_ << "    if (__native_result == nullptr) return std::string();\n";
      out_ << "    return std::string(__native_result);\n";
    } else if (returnsVoid) {
      out_ << "    " << symbol << "(__handle";
      if (!member.params.empty()) {
        out_ << ", ";
      }
      emitCallArguments(member);
      out_ << ");\n";
    } else {
      out_ << "    return " << symbol << "(__handle";
      if (!member.params.empty()) {
        out_ << ", ";
      }
      emitCallArguments(member);
      out_ << ");\n";
    }
    out_ << "  }\n";
  }

  out_ << "\n private:\n";
  out_ << "  void* __handle = nullptr;\n";
  out_ << "};\n\n";
}

void CppEmitter::emitFunction(const Decl& decl) {
  if (decl.isNative) {
    emitNativeFunction(decl);
    return;
  }
  emitAnnotations(decl.annotations);
  fields_.clear();
  typeParams_.clear();
  smartLocals_.clear();
  for (const GenericParam& param : decl.generics) {
    typeParams_.insert(param.name);
  }

  if (!decl.generics.empty()) {
    out_ << "template <";
    for (std::size_t i = 0; i < decl.generics.size(); ++i) {
      if (i != 0) {
        out_ << ", ";
      }
      out_ << "typename " << sanitize(decl.generics[i].name);
    }
    out_ << ">\n";

    std::string requirements;
    for (const GenericParam& param : decl.generics) {
      if (param.bound == nullptr) {
        continue;
      }
      const std::string name = sanitize(param.name);
      std::string condition;
      if (param.bound->kind == TypeExprKind::Named &&
          param.bound->name == "integer") {
        condition = "std::is_integral_v<" + name + ">";
      } else if (param.bound->kind == TypeExprKind::Named) {
        condition = "std::is_base_of_v<" +
                    typeToString(param.bound.get()) + ", " + name + ">";
      }
      if (!condition.empty()) {
        if (!requirements.empty()) {
          requirements += " && ";
        }
        requirements += condition;
      }
    }
    if (!requirements.empty()) {
      out_ << "requires (" << requirements << ")\n";
    }
  }

  emitReturnType(decl);
  out_ << ' ' << sanitize(decl.name);
  emitParams(decl.params);
  if (decl.body) {
    out_ << " {\n";
    depth_ = 1;
    currentResult_ = decl.isResult || decl.isExpect;
    currentReturnType_ = typeToString(decl.type.get());
    const Decl* previousCallable = currentCallable_;
    currentCallable_ = &decl;
    locals_.clear();
    locals_.emplace_back();
    for (const Param& param : decl.params) {
      locals_.back().insert(param.name);
    }
    emitBlock(decl.body.get());
    currentCallable_ = previousCallable;
    locals_.pop_back();
    depth_ = 0;
    currentResult_ = false;
    currentReturnType_.clear();
    out_ << "}\n\n";
  } else {
    out_ << ";\n\n";
  }
  typeParams_.clear();
}

void CppEmitter::emitConst(const Decl& decl) {
  emitAnnotations(decl.annotations);
  const Value* value = constant(decl.name);
  const bool isFix = decl.resolvedType != nullptr &&
                     decl.resolvedType->kind == TypeKind::Fix;
  out_ << ((value != nullptr && !isFix) ? "constexpr " : "const ");
  emitStorageType(decl.type.get(), decl.isUnsigned, decl.length);
  out_ << ' ' << sanitize(decl.name) << " = ";
  if (isFix) {
    const std::string fixName = cppTypeName(decl.resolvedType);
    if (decl.init != nullptr && decl.init->fixLiteral) {
      if (decl.init->fixRawWide) {
        out_ << fixName << "::fromRawBits("
             << formatCppHex64(decl.init->fixRawHigh) << ", "
             << formatCppHex64(decl.init->fixRawLow) << ")";
      } else {
        out_ << fixName << "::fromRaw(static_cast<std::int64_t>("
             << decl.init->fixRaw << "))";
      }
    } else if (value != nullptr && value->kind == Value::Kind::Int) {
      out_ << fixName << "::fromInteger(static_cast<std::int64_t>("
           << value->intValue << "))";
    } else if (value != nullptr && value->kind == Value::Kind::Fraction) {
      std::ostringstream stream;
      stream << std::setprecision(17) << value->fractionValue;
      out_ << fixName << "::fromDouble(" << stream.str() << ')';
    } else if (decl.init != nullptr) {
      emitInitializer(decl.init.get(), decl.radix);
    } else {
      out_ << "{}";
    }
  } else if (value != nullptr) {
    if (value->kind == Value::Kind::Int && decl.radix != 0) {
      out_ << "static_cast<std::int64_t>("
           << formatCppInteger(value->intValue, decl.radix) << ')';
    } else {
      out_ << literal(*value);
    }
  } else if (decl.init) {
    emitInitializer(decl.init.get(), decl.radix);
  } else {
    out_ << "{}";
  }
  out_ << ";\n\n";
}

void CppEmitter::emitMainWrapper() {
  const Decl* main = nullptr;
  for (const auto& decl : module_.decls) {
    if (decl->kind == DeclKind::Function && decl->name == "main") {
      main = decl.get();
      break;
    }
  }
  if (main == nullptr) {
    return;
  }
  smartLocals_.clear();

  const bool mainResult = main->isResult;
  typeParams_.clear();
  fields_.clear();
  locals_.clear();
  locals_.emplace_back();
  for (const Param& param : main->params) {
    locals_.back().insert(param.name);
  }

  if (mainResult) {
    out_ << "coord_rt::Result<std::int64_t>";
  } else {
    out_ << "std::int64_t";
  }
  out_ << " coord_main";
  emitParams(main->params);
  if (main->body) {
    out_ << " {\n";
    depth_ = 1;
    currentResult_ = mainResult;
    currentReturnType_ = "std::int64_t";
    emitBlock(main->body.get());
    depth_ = 0;
    currentResult_ = false;
    currentReturnType_.clear();
    out_ << "}\n";
  } else {
    out_ << " {}\n";
  }
  locals_.pop_back();
}

void CppEmitter::emitInitializer(const Expr* expr, int radix) {
  const int saved = literalRadix_;
  literalRadix_ = radix;
  emitExpr(expr);
  literalRadix_ = saved;
}

void CppEmitter::emitShareEdgeRecord(const Expr* assign) {
  if (assign == nullptr || assign->kind != ExprKind::Assign ||
      assign->lhs == nullptr || assign->rhs == nullptr) {
    return;
  }
  const Decl* field = nullptr;
  const Expr* owner = nullptr;
  if (assign->lhs->kind == ExprKind::Member &&
      assign->lhs->lhs != nullptr &&
      assign->lhs->lhs->resolvedType != nullptr) {
    field = fieldOf(assign->lhs->lhs->resolvedType->decl, assign->lhs->name);
    owner = assign->lhs->lhs.get();
  } else if (assign->lhs->kind == ExprKind::Name && currentClassDecl_ != nullptr) {
    field = fieldOf(currentClassDecl_, assign->lhs->name);
    owner = nullptr;
  }
  if (field == nullptr || !field->isShare) {
    return;
  }
  if (assign->rhs->kind != ExprKind::Name &&
      assign->rhs->kind != ExprKind::Member &&
      assign->rhs->kind != ExprKind::This &&
      assign->rhs->kind != ExprKind::NullLit) {
    return;
  }
  indent();
  out_ << "coord_rt::recordShareEdge(";
  if (owner != nullptr) {
    out_ << "coord_rt::shareObjectAddress(";
    emitExpr(owner);
    out_ << ')';
  } else {
    out_ << "this";
  }
  out_ << ", ";
  if (assign->rhs->kind == ExprKind::NullLit) {
    out_ << "nullptr";
  } else {
    out_ << "coord_rt::shareObjectAddress(";
    emitExpr(assign->rhs.get());
    out_ << ')';
  }
  out_ << ");\n";
}

void CppEmitter::emitBlock(const Stmt* block) {
  if (block == nullptr) {
    return;
  }
  const bool hasScope = block->kind == StmtKind::Block;
  if (hasScope) {
    locals_.emplace_back();
  }
  for (const auto& stmt : block->statements) {
    emitStmt(stmt.get());
  }
  if (hasScope) {
    locals_.pop_back();
  }
}

const Pattern* CppEmitter::patternInner(const Pattern* pattern) const {
  if (pattern != nullptr && pattern->kind == PatternKind::Guard) {
    return pattern->left.get();
  }
  return pattern;
}

void CppEmitter::emitPatternBindings(const Pattern* pattern,
                                     const std::string& value) {
  const Pattern* inner = patternInner(pattern);
  if (inner != nullptr && inner->kind == PatternKind::Bind) {
    indent();
    out_ << "auto " << sanitize(inner->name) << " = " << value << ";\n";
  }
}

void CppEmitter::emitPatternCondition(const Pattern* pattern,
                                      const std::string& value) {
  if (pattern == nullptr) {
    out_ << "true";
    return;
  }
  switch (pattern->kind) {
    case PatternKind::Wildcard:
    case PatternKind::Bind:
      out_ << "true";
      return;
    case PatternKind::Literal:
      out_ << '(' << value << " == ";
      emitExpr(pattern->value.get());
      out_ << ')';
      return;
    case PatternKind::Path:
      if (pattern->enumBehavior) {
        out_ << '(' << value << ".raw() == " << sanitize(pattern->enumName)
             << "::" << sanitize(pattern->variant) << ".raw())";
      } else {
        out_ << '(' << value << " == " << sanitize(pattern->enumName) << "::"
             << sanitize(pattern->variant) << ')';
      }
      return;
    case PatternKind::Range:
      out_ << "((" << value << " >= ";
      emitExpr(pattern->left != nullptr ? pattern->left->value.get()
                                        : nullptr);
      out_ << ") && (" << value << ' '
           << (pattern->inclusive ? "<=" : "<") << ' ';
      emitExpr(pattern->right != nullptr ? pattern->right->value.get()
                                         : nullptr);
      out_ << "))";
      return;
    case PatternKind::Or:
      out_ << '(';
      emitPatternCondition(pattern->left.get(), value);
      out_ << " || ";
      emitPatternCondition(pattern->right.get(), value);
      out_ << ')';
      return;
    case PatternKind::Guard:
      emitPatternCondition(pattern->left.get(), value);
      return;
  }
}

void CppEmitter::emitMatchBranches(const Stmt* stmt, std::size_t index,
                                   const std::string& value) {
  if (index >= stmt->matchPatterns.size() ||
      index >= stmt->switchBodies.size()) {
    return;
  }
  const Pattern* pattern = stmt->matchPatterns[index].get();
  const Pattern* inner = patternInner(pattern);
  const bool hasBinding =
      inner != nullptr && inner->kind == PatternKind::Bind;
  if (hasBinding) {
    indent();
    out_ << "{\n";
    ++depth_;
    emitPatternBindings(pattern, value);
  }
  const std::string matched = "__matchOk" + std::to_string(tempCounter_++);
  indent();
  out_ << "bool " << matched << " = ";
  emitPatternCondition(pattern, value);
  out_ << ";\n";
  if (pattern != nullptr && pattern->kind == PatternKind::Guard &&
      pattern->guard != nullptr) {
    indent();
    out_ << "if (" << matched << ") " << matched << " = ";
    emitExpr(pattern->guard.get());
    out_ << ";\n";
  }
  indent();
  out_ << "if (" << matched << ") {\n";
  ++depth_;
  if (stmt->switchBodies[index]->kind == StmtKind::Block) {
    emitBlock(stmt->switchBodies[index].get());
  } else {
    emitStmt(stmt->switchBodies[index].get());
  }
  --depth_;
  indent();
  out_ << "}\n";
  if (index + 1 < stmt->matchPatterns.size()) {
    indent();
    out_ << "else {\n";
    ++depth_;
    emitMatchBranches(stmt, index + 1, value);
    --depth_;
    indent();
    out_ << "}\n";
  }
  if (hasBinding) {
    --depth_;
    indent();
    out_ << "}\n";
  }
}

void CppEmitter::emitLockGuard(const Expr* expr, Stmt::LockMode mode) {
  if (expr == nullptr) {
    return;
  }
  const Type* mutexType = expr->resolvedType;
  const bool sharedMutex =
      mutexType != nullptr && mutexType->kind == TypeKind::SharedMutex;
  const bool timedMutex =
      mutexType != nullptr && mutexType->kind == TypeKind::TimedMutex;
  indent();
  if (mode == Stmt::LockMode::Shared) {
    // Read lock: multiple @Lock(Shared, ...) blocks may hold it at once.
    out_ << "std::shared_lock<std::shared_mutex> __lock_" << tempCounter_++
         << '(';
  } else if (mode == Stmt::LockMode::Reentrant) {
    // Reentrant: the same thread may enter the block again; std::recursive_mutex
    // tracks the recursion depth, so no extra runtime state is needed.
    out_ << "std::lock_guard<std::recursive_mutex> __lock_" << tempCounter_++
         << '(';
  } else if (sharedMutex) {
    // Write lock on a SharedMutex excludes readers and other writers.
    out_ << "std::unique_lock<std::shared_mutex> __lock_" << tempCounter_++
         << '(';
  } else if (timedMutex) {
    // TimedMutex only supports exclusive locking; try-lock/timeouts stay opt-in
    // through the manual methods.
    out_ << "std::lock_guard<std::timed_mutex> __lock_" << tempCounter_++
         << '(';
  } else {
    out_ << "std::lock_guard<std::mutex> __lock_" << tempCounter_++ << '(';
  }
  emitExpr(expr);
  out_ << ");\n";
}

void CppEmitter::emitMatch(const Stmt* stmt) {
  const std::string value = "__match" + std::to_string(tempCounter_++);
  indent();
  out_ << "{\n";
  ++depth_;
  indent();
  out_ << "auto " << value << " = ";
  emitExpr(stmt->condition.get());
  out_ << ";\n";
  emitMatchBranches(stmt, 0, value);
  --depth_;
  indent();
  out_ << "}\n";
}

void CppEmitter::emitStmt(const Stmt* stmt) {
  if (stmt == nullptr) {
    return;
  }
  switch (stmt->kind) {
    case StmtKind::Block: {
      if (stmt->blockRetention == BlockRetention::Compile) {
        line("// @Retention(Compile) block executed by the compiler");
        return;
      }
      line("{");
      ++depth_;
      if (stmt->hasLock &&
          (stmt->lockMode == Stmt::LockMode::Exclusive ||
           stmt->lockMode == Stmt::LockMode::Shared ||
           stmt->lockMode == Stmt::LockMode::Reentrant)) {
        emitLockGuard(stmt->lockMutex.get(), stmt->lockMode);
      }
      std::string transactionGuard;
      for (const AnnotationUse& use : stmt->annotations) {
        if (use.name != "Transaction" || use.args.size() != 1 ||
            use.args[0] == nullptr ||
            use.args[0]->resolvedType == nullptr) {
          continue;
        }
        transactionGuard = "__tx" + std::to_string(tempCounter_++);
        indent();
        out_ << "coord_rt::TransactionGuard<"
             << cppTypeName(use.args[0]->resolvedType) << "> "
             << transactionGuard << '(';
        emitExpr(use.args[0].get());
        out_ << ");\n";
        break;
      }
      std::vector<std::pair<std::string, std::string>> savedCaptures;
      for (const Stmt::LockCaptureSpec& capture : stmt->lockCaptures) {
        if (capture.kind != Stmt::LockCaptureKind::Value) {
          continue;
        }
        const std::string alias =
            "__lockcap" + std::to_string(tempCounter_++) + "_" +
            sanitize(capture.name);
        indent();
        out_ << "auto " << alias << " = " << sanitize(capture.name) << ";\n";
        const auto existing = valueCaptures_.find(capture.name);
        savedCaptures.emplace_back(
            capture.name,
            existing == valueCaptures_.end() ? std::string() : existing->second);
        valueCaptures_[capture.name] = alias;
      }
      emitBlock(stmt);
      for (const auto& entry : savedCaptures) {
        if (entry.second.empty()) {
          valueCaptures_.erase(entry.first);
        } else {
          valueCaptures_[entry.first] = entry.second;
        }
      }
      if (!transactionGuard.empty()) {
        indent();
        out_ << transactionGuard << ".commit();\n";
      }
      --depth_;
      line("}");
      return;
    }
    case StmtKind::Var: {
      if (stmt->constructureInit && stmt->constructureCtor != nullptr) {
        const Decl* owner =
            stmt->type != nullptr && stmt->type->resolved != nullptr
                ? stmt->type->resolved->decl
                : nullptr;
        const Decl* constructTrap = proxyTrap(owner, "Construct");
        if (constructTrap == nullptr && owner != nullptr && owner->isProxy &&
            owner->proxyPolicy == ProxyPolicy::Abort) {
          indent();
          out_ << "coord_rt::optionalCheck(nullptr, \"proxy construction "
                  "aborted\");\n";
        }
        if (constructTrap != nullptr) {
          indent();
          out_ << trapCallName(owner, *constructTrap) << '(';
          for (std::size_t i = 0; i < stmt->constructureOrder.size(); ++i) {
            if (i != 0) {
              out_ << ", ";
            }
            emitInitializer(stmt->constructureArgs[stmt->constructureOrder[i]]
                                .value.get(),
                            stmt->radix);
          }
          out_ << ");\n";
        }
        indent();
        emitStorageType(stmt->type.get(), stmt->isUnsigned, stmt->length);
        out_ << ' ' << sanitize(stmt->name) << " = ";
        out_ << typeToString(stmt->type.get()) << '(';
        for (std::size_t i = 0; i < stmt->constructureOrder.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          emitInitializer(stmt->constructureArgs[stmt->constructureOrder[i]]
                              .value.get(),
                          stmt->radix);
        }
        out_ << ");\n";
        if (!locals_.empty()) {
          locals_.back().insert(stmt->name);
        }
        return;
      }
      if (stmt->expr != nullptr &&
          stmt->expr->kind == ExprKind::ObjectLit) {
        indent();
        emitStorageType(stmt->type.get(), stmt->isUnsigned, stmt->length);
        out_ << ' ' << sanitize(stmt->name) << "{};\n";
        for (ObjectField& field : stmt->expr->fields) {
          auto base = std::make_unique<Expr>();
          base->kind = ExprKind::Name;
          base->name = stmt->name;
          base->resolvedType = stmt->expr->resolvedType;
          auto member = std::make_unique<Expr>();
          member->kind = ExprKind::Member;
          member->name = field.name;
          member->lhs = std::move(base);
          auto assign = std::make_unique<Expr>();
          assign->kind = ExprKind::Assign;
          assign->op = "=";
          assign->lhs = std::move(member);
          assign->rhs = std::move(field.value);
          indent();
          emitExpr(assign.get());
          out_ << ";\n";
        }
        return;
      }
      if (stmt->isUnique || stmt->isShare || stmt->isWeak) {
        const bool unique = stmt->isUnique;
        const bool weak = stmt->isWeak;
        indent();
        out_ << smartPointerOpen(stmt->isUnique, stmt->isShare, weak)
             << typeToString(stmt->type.get()) << "> "
             << sanitize(stmt->name);
        const Expr* init = stmt->expr.get();
        if (weak) {
          if (init != nullptr && init->kind != ExprKind::NullLit) {
            out_ << " = ";
            emitInitializer(init, stmt->radix);
          } else {
            out_ << "{}";
          }
        } else if (stmt->braceInit) {
          out_ << " = " << (unique ? "std::make_unique<" : "coord_rt::makeShared<")
               << typeToString(stmt->type.get()) << ">(";
          for (std::size_t i = 0; i < stmt->initArgs.size(); ++i) {
            if (i != 0) {
              out_ << ", ";
            }
            emitInitializer(stmt->initArgs[i].get(), stmt->radix);
          }
          out_ << ')';
        } else if (init != nullptr && init->kind == ExprKind::Name &&
                   smartLocals_.count(init->name) != 0) {
          if (unique) {
            out_ << " = std::move(" << sanitize(init->name) << ')';
          } else {
            out_ << " = " << sanitize(init->name);
          }
        } else if (init != nullptr && init->kind == ExprKind::Call &&
                   init->lhs != nullptr &&
                   init->lhs->kind == ExprKind::Name) {
          out_ << " = " << (unique ? "std::make_unique<" : "coord_rt::makeShared<")
               << typeToString(stmt->type.get()) << ">(";
          for (std::size_t i = 0; i < init->args.size(); ++i) {
            if (i != 0) {
              out_ << ", ";
            }
            emitInitializer(init->args[i].get(), stmt->radix);
          }
          out_ << ')';
        } else if (init != nullptr && init->kind != ExprKind::NullLit) {
          out_ << " = " << (unique ? "std::unique_ptr<" : "std::shared_ptr<")
               << typeToString(stmt->type.get()) << ">(";
          emitInitializer(init, stmt->radix);
          out_ << ')';
        }
        out_ << ";\n";
        if (!weak) {
          smartLocals_[stmt->name] =
              (unique ? 1 : 2) | (stmt->isOptional ? 4 : 0);
        }
        if (!locals_.empty()) {
          locals_.back().insert(stmt->name);
        }
        return;
      }
      if (stmt->type != nullptr &&
          stmt->type->kind == TypeExprKind::Ref &&
          stmt->type->inner != nullptr) {
        const Expr* init = stmt->expr.get();
        const bool direct =
            init != nullptr &&
            (init->kind == ExprKind::Name || init->kind == ExprKind::Member ||
             init->kind == ExprKind::Index || init->kind == ExprKind::This ||
             init->kind == ExprKind::Super);
        if (direct) {
          indent();
          out_ << typeToString(stmt->type.get()) << ' '
               << sanitize(stmt->name) << " = ";
          emitInitializer(init, stmt->radix);
          out_ << ";\n";
        } else {
          const std::string temporary =
              "__ref" + std::to_string(refTemps_++);
          indent();
          emitStorageType(stmt->type->inner.get(), stmt->isUnsigned,
                          stmt->length);
          out_ << ' ' << temporary << " = ";
          if (init != nullptr) {
            emitInitializer(init, stmt->radix);
          } else {
            out_ << "{}";
          }
          out_ << ";\n";
          indent();
          out_ << typeToString(stmt->type.get()) << ' '
               << sanitize(stmt->name) << " = " << temporary << ";\n";
        }
        if (!locals_.empty()) {
          locals_.back().insert(stmt->name);
        }
        return;
      }
      indent();
      emitStorageType(stmt->type.get(), stmt->isUnsigned, stmt->length);
      out_ << ' ' << sanitize(stmt->name);
      if (stmt->braceInit) {
        out_ << '{';
        for (std::size_t i = 0; i < stmt->initArgs.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          emitInitializer(stmt->initArgs[i].get(), stmt->radix);
        }
        out_ << '}';
      } else if (stmt->directInit && stmt->expr != nullptr &&
          stmt->expr->kind == ExprKind::Call) {
        const auto& args = stmt->expr->args;
        if (args.empty()) {
          out_ << " = " << typeToString(stmt->type.get()) << "()";
        } else {
          out_ << '(';
          for (std::size_t i = 0; i < args.size(); ++i) {
            if (i != 0) {
              out_ << ", ";
            }
            emitInitializer(args[i].get(), stmt->radix);
          }
          out_ << ')';
        }
      } else if (stmt->expr != nullptr) {
        out_ << " = ";
        emitInitializer(stmt->expr.get(), stmt->radix);
      } else if (stmt->isOptional && stmt->type != nullptr &&
                 stmt->type->resolved != nullptr &&
                 stmt->type->resolved->kind == TypeKind::Pointer) {
        out_ << " = nullptr";
      } else {
        out_ << "{}";
      }
      out_ << ";\n";
      if (!locals_.empty()) {
        locals_.back().insert(stmt->name);
      }
      return;
    }
    case StmtKind::Expr:
      if (stmt->expr != nullptr && stmt->expr->kind == ExprKind::Call &&
          stmt->expr->lhs != nullptr &&
          stmt->expr->lhs->kind == ExprKind::Name &&
          stmt->expr->lhs->name == "line" && stmt->expr->args.size() == 2 &&
          stmt->expr->args[0] != nullptr &&
          stmt->expr->args[0]->kind == ExprKind::StringLit &&
          stmt->expr->args[1] != nullptr &&
          stmt->expr->args[1]->kind == ExprKind::IntLit) {
        out_ << "#line " << stmt->expr->args[1]->intValue << " \""
             << escapeString(stmt->expr->args[0]->stringValue) << "\"\n";
        return;
      }
      if (currentResult_ && isResultValue(stmt->expr.get())) {
        const std::string temporary =
            "__result" + std::to_string(tempCounter_++);
        indent();
        out_ << "auto " << temporary << " = ";
        emitExpr(stmt->expr.get());
        out_ << ";\n";
        indent();
        out_ << "if (!" << temporary << ".ok) { return " << temporary
             << "; }\n";
        return;
      }
      line("{");
      ++depth_;
      indent();
      emitExpr(stmt->expr.get());
      out_ << ";\n";
      emitShareEdgeRecord(stmt->expr.get());
      --depth_;
      line("}");
      return;
    case StmtKind::If:
      if (stmt->isLet) {
        const std::string temporary =
            "__let" + std::to_string(tempCounter_++);
        if (stmt->expr->resolvedType != nullptr &&
            stmt->expr->resolvedType->kind == TypeKind::Pointer) {
          indent();
          out_ << "if (auto " << temporary << " = ";
          emitExpr(stmt->expr.get());
          out_ << "; " << temporary << " != nullptr) {\n";
          ++depth_;
          indent();
          out_ << "auto " << sanitize(stmt->letName) << " = "
               << '*' << temporary << ";\n";
          emitStmt(stmt->thenBranch.get());
          --depth_;
          indent();
          out_ << "}";
          if (stmt->elseBranch) {
            out_ << " else ";
            emitStmt(stmt->elseBranch.get());
          } else {
            out_ << '\n';
          }
          return;
        }
        indent();
        out_ << "if (auto " << temporary << " = ";
        emitExpr(stmt->expr.get());
        out_ << "; " << temporary << ".ok) {\n";
        ++depth_;
        indent();
        out_ << "auto " << sanitize(stmt->letName) << " = " << temporary
             << ".value;\n";
        emitStmt(stmt->thenBranch.get());
        --depth_;
        indent();
        out_ << "}";
        if (stmt->elseBranch) {
          out_ << " else ";
          emitStmt(stmt->elseBranch.get());
        } else {
          out_ << '\n';
        }
        return;
      }
      indent();
      out_ << "if (";
      emitExpr(stmt->condition.get());
      out_ << ") ";
      emitStmt(stmt->thenBranch.get());
      if (stmt->elseBranch) {
        line("else");
        emitStmt(stmt->elseBranch.get());
      }
      return;
    case StmtKind::ForIn:
      indent();
      out_ << "for (const auto& " << sanitize(stmt->name) << " : ";
      emitExpr(stmt->expr.get());
      out_ << ") ";
      emitStmt(stmt->thenBranch.get());
      return;
    case StmtKind::Switch: {
      if (stmt->isMatch) {
        emitMatch(stmt);
        return;
      }
      const std::string temporary =
          "__switch" + std::to_string(tempCounter_++);
      indent();
      out_ << "{\n";
      ++depth_;
      indent();
      out_ << "auto " << temporary << " = ";
      emitExpr(stmt->condition.get());
      out_ << ";\n";
      bool first = true;
      for (std::size_t i = 0;
           i < stmt->switchCaseValues.size() &&
           i < stmt->switchBodies.size();
           ++i) {
        indent();
        const auto& values = stmt->switchCaseValues[i];
        if (values.empty()) {
          out_ << "else ";
        } else {
          if (!first) {
            out_ << "else ";
          }
          out_ << "if (";
          for (std::size_t j = 0; j < values.size(); ++j) {
            if (j != 0) {
              out_ << " || ";
            }
            out_ << temporary << " == ";
            emitExpr(values[j].get());
          }
          out_ << ") ";
        }
        out_ << "{\n";
        ++depth_;
        if (stmt->switchBodies[i]->kind == StmtKind::Block) {
          emitBlock(stmt->switchBodies[i].get());
        } else {
          emitStmt(stmt->switchBodies[i].get());
        }
        --depth_;
        indent();
        out_ << "}\n";
        first = false;
      }
      --depth_;
      indent();
      out_ << "}\n";
      return;
    }
    case StmtKind::Destructure: {
      const std::string temporary =
          "__destructure" + std::to_string(tempCounter_++);
      if (stmt->optionalDestructure) {
        const std::string source = temporary + "_source";
        indent();
        out_ << "auto&& " << source << " = ";
        emitExpr(stmt->expr.get());
        out_ << ";\n";
        if (stmt->proxyPolicy == ProxyPolicy::Skip &&
            !stmt->optionalDestructureNarrowed) {
          for (const DestructureBinding& binding : stmt->destructureBindings) {
            indent();
            emitStorageType(binding.type.get(), false, 0);
            out_ << ' ' << sanitize(binding.name) << "{};\n";
          }
          return;
        }
        if (stmt->proxyPolicy == ProxyPolicy::Abort &&
            !stmt->optionalDestructureNarrowed) {
          indent();
          out_ << "coord_rt::optionalCheck(" << source
               << ", \"optional destructuring on a null value\");\n";
        }
        indent();
        out_ << "auto&& " << temporary << " = ";
        if (stmt->proxyPolicy == ProxyPolicy::Default &&
            !stmt->optionalDestructureNarrowed &&
            stmt->optionalDefaultRef != nullptr) {
          out_ << "((" << source << ") ? *" << source << " : (";
          emitExpr(stmt->optionalDefaultRef);
          out_ << "))";
        } else if (stmt->optionalDestructureNarrowed) {
          out_ << "*" << source;
        } else {
          out_ << "*" << source;
        }
        out_ << ";\n";
      } else {
        indent();
        out_ << "auto&& " << temporary << " = ";
        emitExpr(stmt->expr.get());
        out_ << ";\n";
      }
      const Decl* owner = proxyOwner(stmt->expr.get());
      const Decl* trap = proxyTrap(owner, "Destructure");
      const Decl* instanceTrap = proxyInstanceTrap(owner, "Destructure");
      const bool runtimeTrap = instanceTrap != nullptr;
      const Decl* selectedTrap =
          runtimeTrap ? instanceTrap : trap;
      if (selectedTrap == nullptr && owner != nullptr && owner->isProxy &&
          owner->proxyPolicy == ProxyPolicy::Abort) {
        indent();
        out_ << "coord_rt::optionalCheck(nullptr, \"proxy destructuring "
                "aborted\");\n";
      }
      const auto emitTrap = [&](const DestructureBinding& binding) {
        if (selectedTrap == nullptr) {
          return;
        }
        if (runtimeTrap && owner != nullptr) {
          const std::string handler = sanitize(owner->proxyHandler);
          indent();
          out_ << handler << "& __destructure_proxy = "
               << "coord_rt::proxyHandler<" << handler
               << ">((const void*)&" << temporary << ");\n";
          indent();
          out_ << "__destructure_proxy." << sanitize(selectedTrap->name)
               << '(';
          if (!selectedTrap->params.empty()) {
            out_ << '"' << escapeString(binding.name) << '"';
          }
          out_ << ");\n";
        } else {
          indent();
          out_ << trapCallName(owner, *selectedTrap) << '(';
          if (!selectedTrap->params.empty()) {
            out_ << '"' << escapeString(binding.name) << '"';
          }
          out_ << ");\n";
        }
      };
      if (stmt->destructureMethod != nullptr) {
        for (const DestructureBinding& binding :
             stmt->destructureBindings) {
          indent();
          emitStorageType(binding.type.get(), false, 0);
          out_ << ' ' << sanitize(binding.name) << "{};\n";
          emitTrap(binding);
        }
        indent();
        out_ << temporary << '.'
             << sanitize(stmt->destructureMethod->name) << '(';
        for (std::size_t i = 0; i < stmt->destructureBindings.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          out_ << sanitize(stmt->destructureBindings[i].name);
        }
        out_ << ");\n";
        return;
      }
      for (const DestructureBinding& binding : stmt->destructureBindings) {
        emitTrap(binding);
        indent();
        emitStorageType(binding.type.get(), false, 0);
        out_ << ' ' << sanitize(binding.name) << " = ";
        auto base = std::make_unique<Expr>();
        base->kind = ExprKind::Name;
        base->name = temporary;
        base->resolvedType = stmt->expr->resolvedType;
        Expr member;
        member.kind = ExprKind::Member;
        member.name = binding.name;
        member.lhs = std::move(base);
        emitExpr(&member);
        out_ << ";\n";
      }
      return;
    }
    case StmtKind::While:
      indent();
      out_ << "while (";
      emitExpr(stmt->condition.get());
      out_ << ") ";
      emitStmt(stmt->thenBranch.get());
      return;
    case StmtKind::Return:
      indent();
      out_ << "return";
      if (stmt->expr) {
        out_ << ' ';
        if (currentResult_ && isErrorCall(stmt->expr.get()) &&
            !stmt->expr->args.empty()) {
          out_ << "coord_rt::Result<" << currentReturnType_
               << ">::failure(";
          emitExpr(stmt->expr->args[0].get());
          out_ << ')';
        } else if (currentResult_ && !isResultValue(stmt->expr.get())) {
          out_ << "coord_rt::Result<" << currentReturnType_
               << ">::success(";
          emitExpr(stmt->expr.get());
          out_ << ')';
        } else if (currentCallable_ != nullptr &&
                   (currentCallable_->isUnique ||
                    currentCallable_->isShare) &&
                   stmt->expr->kind == ExprKind::Call &&
                   stmt->expr->lhs != nullptr &&
                   stmt->expr->lhs->kind == ExprKind::Name) {
          out_ << (currentCallable_->isUnique ? "std::make_unique<"
                                              : "coord_rt::makeShared<")
               << sanitize(stmt->expr->lhs->name) << ">(";
          for (std::size_t i = 0; i < stmt->expr->args.size(); ++i) {
            if (i != 0) {
              out_ << ", ";
            }
            emitExpr(stmt->expr->args[i].get());
          }
          out_ << ')';
        } else {
          emitExpr(stmt->expr.get());
        }
      }
      out_ << ";\n";
      return;
    case StmtKind::Break:
      line("break;");
      return;
    case StmtKind::Continue:
      line("continue;");
      return;
    case StmtKind::Destroy:
      indent();
      out_ << "// destructor declaration erased; C++ destroys the member "
              "after the destructor body\n";
      return;
  }
}

bool CppEmitter::isResultCall(const Expr* expr) const {
  if (expr == nullptr || expr->kind != ExprKind::Call ||
      expr->lhs == nullptr || expr->lhs->kind != ExprKind::Name) {
    return false;
  }
  for (const auto& decl : module_.decls) {
    if (decl->kind != DeclKind::Function || decl->name != expr->lhs->name ||
        decl->params.size() != expr->args.size()) {
      continue;
    }
    return decl->isResult || decl->isExpect;
  }
  return false;
}

bool CppEmitter::isResultValue(const Expr* expr) const {
  if (expr != nullptr && expr->resolvedType != nullptr &&
      (expr->resolvedType->kind == TypeKind::Result ||
       expr->resolvedType->kind == TypeKind::Expect)) {
    return true;
  }
  // Keep the declaration-based fallback: a free-function call is a Result call
  // even if a future front end leaves resolvedType unset.
  return isResultCall(expr);
}

bool CppEmitter::isErrorCall(const Expr* expr) const {
  return expr != nullptr && expr->kind == ExprKind::Call &&
         expr->lhs != nullptr && expr->lhs->kind == ExprKind::Name &&
         expr->lhs->name == "error";
}

void CppEmitter::emitExpr(const Expr* expr) {
  if (expr == nullptr) {
    return;
  }
  switch (expr->kind) {
    case ExprKind::IntLit:
      out_ << "static_cast<std::int64_t>("
           << formatCppInteger(expr->intValue, literalRadix_) << ')';
      return;
    case ExprKind::FractionLit: {
      if (expr->fixLiteral && expr->resolvedType != nullptr &&
          expr->resolvedType->kind == TypeKind::Fix) {
        out_ << "coord_rt::Fix<" << expr->resolvedType->power << ", "
             << expr->resolvedType->radix << ", "
             << expr->resolvedType->length << ">::";
        if (expr->fixRawWide) {
          out_ << "fromRawBits(" << formatCppHex64(expr->fixRawHigh) << ", "
               << formatCppHex64(expr->fixRawLow) << ")";
        } else {
          out_ << "fromRaw(" << expr->fixRaw << "LL)";
        }
        return;
      }
      std::ostringstream stream;
      stream << std::setprecision(17) << expr->fractionValue;
      std::string text = stream.str();
      if (text.find('.') == std::string::npos &&
          text.find('e') == std::string::npos &&
          text.find('E') == std::string::npos) {
        text += ".0";
      }
      out_ << text;
      return;
    }
    case ExprKind::ImaginaryLit: {
      const Type* type = expr->resolvedType;
      const Type* component =
          type != nullptr && type->kind == TypeKind::Complex ? type->pointee
                                                            : nullptr;
      if (component != nullptr && component->kind == TypeKind::Fix) {
        const std::string fixName = cppTypeName(component);
        out_ << "coord_rt::Complex<" << fixName << ">(" << fixName
             << "::fromInteger(0), ";
        if (expr->fixLiteral) {
          out_ << fixName << "::";
          if (expr->fixRawWide) {
            out_ << "fromRawBits(" << formatCppHex64(expr->fixRawHigh) << ", "
                 << formatCppHex64(expr->fixRawLow) << ")";
          } else {
            out_ << "fromRaw(" << expr->fixRaw << "LL)";
          }
        } else {
          out_ << fixName << "::fromInteger(" << expr->intValue << ")";
        }
        out_ << ')';
        return;
      }
      std::ostringstream stream;
      const double value = expr->fractionText.empty()
                               ? static_cast<double>(expr->intValue)
                               : expr->fractionValue;
      stream << std::setprecision(17) << value;
      std::string text = stream.str();
      if (text.find('.') == std::string::npos &&
          text.find('e') == std::string::npos &&
          text.find('E') == std::string::npos) {
        text += ".0";
      }
      out_ << "coord_rt::Complex<double>(0.0, " << text << ')';
      return;
    }
    case ExprKind::CharLit:
      out_ << charLiteral(expr->charValue);
      return;    case ExprKind::BoolLit:
      out_ << (expr->boolValue ? "true" : "false");
      return;
    case ExprKind::NullLit:
      out_ << "nullptr";
      return;
    case ExprKind::StringLit:
      out_ << "std::string(\"" << escapeString(expr->stringValue) << "\")";
      return;
    case ExprKind::Name: {
      const auto captured = valueCaptures_.find(expr->name);
      if (captured != valueCaptures_.end() && !expr->optionalAccess) {
        out_ << captured->second;
        return;
      }
      if (expr->optionalAccess) {
        const std::string name = sanitize(expr->name);
        if (expr->proxyPolicy == ProxyPolicy::Abort) {
          out_ << "(coord_rt::optionalAbort(" << name << ", \""
               << escapeString(expr->proxyMessage.empty()
                                   ? "optional value is null"
                                   : expr->proxyMessage)
               << "\"))";
          return;
        }
        if (expr->proxyPolicy == ProxyPolicy::Skip) {
          out_ << "((" << name << ") ? *" << name
               << " : std::remove_reference_t<decltype(*" << name << ")>{} )";
          return;
        }
        if (expr->proxyPolicy == ProxyPolicy::Default &&
            expr->optionalDefault != nullptr) {
          out_ << "((" << name << ") ? *" << name << " : (";
          emitExpr(expr->optionalDefault);
          out_ << "))";
          return;
        }
      }
      bool isLocal = false;
      for (const auto& scope : locals_) {
        if (scope.count(expr->name) != 0) {
          isLocal = true;
          break;
        }
      }
      if (!isLocal && fields_.count(expr->name) != 0) {
        out_ << "this->";
      }
      out_ << sanitize(expr->name);
      return;
    }
    case ExprKind::This:
      out_ << "(*this)";
      return;
    case ExprKind::Super:
      out_ << "(*this)";
      return;
    case ExprKind::Unary:
      if (expr->op == "-" && expr->lhs != nullptr &&
          expr->lhs->resolvedType != nullptr &&
          expr->lhs->resolvedType->kind == TypeKind::Int) {
        out_ << "coord_rt::checkedNeg(";
        emitExpr(expr->lhs.get());
        out_ << ", \"integer overflow\")";
        return;
      }
      if (expr->op == "*" && expr->optionalAccess) {
        const auto emitSource = [&]() { emitExpr(expr->lhs.get()); };
        if (expr->lhs != nullptr && expr->lhs->optionalCall) {
          if (expr->proxyPolicy == ProxyPolicy::Abort) {
            out_ << "coord_rt::optionalAbort(";
            emitSource();
            out_ << ", \"optional return value is null\")";
            return;
          }
          if (expr->proxyPolicy == ProxyPolicy::Skip) {
            out_ << "([&]() -> std::remove_reference_t<decltype(*";
            emitSource();
            out_ << ")> { auto&& __o = ";
            emitSource();
            out_ << "; return __o ? *__o : "
                    "std::remove_reference_t<decltype(*__o)>{}; }())";
            return;
          }
          if (expr->proxyPolicy == ProxyPolicy::Default &&
              expr->optionalDefault != nullptr) {
            out_ << "([&]() -> std::remove_reference_t<decltype(*";
            emitSource();
            out_ << ")> { auto&& __o = ";
            emitSource();
            out_ << "; return __o ? *__o : (";
            emitExpr(expr->optionalDefault);
            out_ << "); }())";
            return;
          }
        }
        if (expr->proxyPolicy == ProxyPolicy::Abort) {
          out_ << "(coord_rt::optionalAbort(";
          emitSource();
          out_ << ", \""
               << escapeString(expr->proxyMessage.empty()
                                   ? "optional value is null"
                                   : expr->proxyMessage)
               << "\"))";
          return;
        }
        if (expr->proxyPolicy == ProxyPolicy::Skip) {
          out_ << "((";
          emitSource();
          out_ << ") ? *";
          emitSource();
          out_ << " : std::remove_reference_t<decltype(*";
          emitSource();
          out_ << ")>{} )";
          return;
        }
        if (expr->proxyPolicy == ProxyPolicy::Default &&
            expr->optionalDefault != nullptr) {
          out_ << "((";
          emitSource();
          out_ << ") ? *";
          emitSource();
          out_ << " : (";
          emitExpr(expr->optionalDefault);
          out_ << "))";
          return;
        }
      }
      out_ << '(' << expr->op;
      emitExpr(expr->lhs.get());
      out_ << ')';
      return;
    case ExprKind::Binary:
      if ((expr->op == "/" || expr->op == "*") &&
          expr->fixTarget != nullptr && expr->lhs != nullptr &&
          expr->rhs != nullptr && expr->lhs->resolvedType != nullptr &&
          expr->rhs->resolvedType != nullptr) {
        const Type* target = expr->fixTarget;
        const bool lhsFix = expr->lhs->resolvedType->kind == TypeKind::Fix;
        const bool rhsFix = expr->rhs->resolvedType->kind == TypeKind::Fix;
        if (expr->op == "/") {
          out_ << (lhsFix && rhsFix
                       ? "coord_rt::fixDivideTo<"
                       : lhsFix ? "coord_rt::fixDivideIntTo<"
                                : "coord_rt::fixIntDivideTo<");
        } else {
          out_ << (lhsFix && rhsFix
                       ? "coord_rt::fixMultiplyTo<"
                       : lhsFix ? "coord_rt::fixMultiplyIntTo<"
                                : "coord_rt::fixIntMultiplyTo<");
        }
        out_ << target->power << ", " << target->radix << ", "
             << target->length << ">(";
        emitExpr(expr->lhs.get());
        out_ << ", ";
        emitExpr(expr->rhs.get());
        out_ << ')';
        return;
      }
      if ((expr->op == "/" || expr->op == "%") &&
          expr->lhs != nullptr && expr->rhs != nullptr &&
          expr->lhs->resolvedType != nullptr &&
          expr->rhs->resolvedType != nullptr &&
          expr->lhs->resolvedType->kind == TypeKind::Int &&
          expr->rhs->resolvedType->kind == TypeKind::Int) {
        out_ << (expr->op == "/" ? "coord_rt::checkedDiv("
                                 : "coord_rt::checkedMod(");
        emitExpr(expr->lhs.get());
        out_ << ", ";
        emitExpr(expr->rhs.get());
        out_ << ", \"integer division by zero\")";
        return;
      }
      if ((expr->op == "<<" || expr->op == ">>") &&
          expr->lhs != nullptr && expr->rhs != nullptr &&
          expr->lhs->resolvedType != nullptr &&
          expr->rhs->resolvedType != nullptr &&
          expr->lhs->resolvedType->kind == TypeKind::Int &&
          expr->rhs->resolvedType->kind == TypeKind::Int) {
        out_ << (expr->op == "<<" ? "coord_rt::checkedShl("
                                  : "coord_rt::checkedShr(");
        emitExpr(expr->lhs.get());
        out_ << ", ";
        emitExpr(expr->rhs.get());
        out_ << ", \"shift out of range\")";
        return;
      }
      if ((expr->op == "+" || expr->op == "-" || expr->op == "*") &&
          expr->lhs != nullptr && expr->rhs != nullptr &&
          expr->lhs->resolvedType != nullptr &&
          expr->rhs->resolvedType != nullptr &&
          expr->lhs->resolvedType->kind == TypeKind::Int &&
          expr->rhs->resolvedType->kind == TypeKind::Int) {
        out_ << (expr->op == "+" ? "coord_rt::checkedAdd("
                                 : expr->op == "-" ? "coord_rt::checkedSub("
                                                   : "coord_rt::checkedMul(");
        emitExpr(expr->lhs.get());
        out_ << ", ";
        emitExpr(expr->rhs.get());
        out_ << ", \"integer overflow\")";
        return;
      }
      out_ << '(';
      emitExpr(expr->lhs.get());
      out_ << ' ' << expr->op << ' ';
      emitExpr(expr->rhs.get());
      out_ << ')';
      return;
    case ExprKind::Inc:
      if (expr->lhs != nullptr && expr->lhs->resolvedType != nullptr &&
          expr->lhs->resolvedType->kind == TypeKind::Int) {
        out_ << (expr->op == "pre" ? "coord_rt::checkedInc("
                                   : "coord_rt::checkedPostInc(");
        emitExpr(expr->lhs.get());
        out_ << ", " << (expr->intValue < 0 ? -1 : 1)
             << ", \"integer overflow\")";
        return;
      }
      out_ << '(';
      if (expr->op == "pre") {
        out_ << (expr->intValue < 0 ? "--" : "++");
        emitExpr(expr->lhs.get());
      } else {
        emitExpr(expr->lhs.get());
        out_ << (expr->intValue < 0 ? "--" : "++");
      }
      out_ << ')';
      return;
    case ExprKind::MethodRef: {
      if (expr->lhs == nullptr) {
        out_ << "nullptr";
        return;
      }
      if (expr->staticRef) {
        out_ << sanitize(expr->lhs->name) << "::" << sanitize(expr->name);
        return;
      }
      if (expr->unboundRef) {
        const Type* function = expr->resolvedType;
        if (function == nullptr || function->alternatives.empty()) {
          out_ << "nullptr";
          return;
        }
        // Receiver-first thunk: `Type::method` becomes a capture-free function
        // value `(T, A...) -> R`, so it also decays to a raw function pointer.
        out_ << "[](";
        for (std::size_t i = 0; i < function->alternatives.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          out_ << cppTypeName(function->alternatives[i]) << " __arg" << i;
        }
        out_ << ") -> " << cppTypeName(function->returnType)
             << " { return __arg0." << sanitize(expr->name) << '(';
        for (std::size_t i = 1; i < function->alternatives.size(); ++i) {
          if (i != 1) {
            out_ << ", ";
          }
          out_ << "__arg" << i;
        }
        out_ << "); }";
        return;
      }
      const std::string receiverName = expr->lhs->name;
      const std::string receiver = sanitize(receiverName);
      const bool smart = smartLocals_.count(receiverName) != 0;
      const std::size_t arity =
          expr->resolvedType != nullptr
              ? expr->resolvedType->alternatives.size()
              : 0;
      out_ << "[&" << receiver << "](";
      for (std::size_t i = 0; i < arity; ++i) {
        if (i != 0) {
          out_ << ", ";
        }
        out_ << "auto __arg" << i;
      }
      out_ << ") -> decltype(auto) { return " << receiver
           << (smart ? "->" : ".") << sanitize(expr->name) << '(';
      for (std::size_t i = 0; i < arity; ++i) {
        if (i != 0) {
          out_ << ", ";
        }
        out_ << "__arg" << i;
      }
      out_ << "); }";
      return;
    }
    case ExprKind::IfExpr: {
      if (expr->ifExpr == nullptr) {
        out_ << "0";
        return;
      }
      out_ << '(';
      emitExpr(expr->ifExpr->condition.get());
      out_ << " ? ";
      emitExpr(expr->ifExpr->thenValue.get());
      out_ << " : ";
      emitExpr(expr->ifExpr->elseValue.get());
      out_ << ')';
      return;
    }
    case ExprKind::Lambda: {
      const bool captureFree =
          expr->lambda != nullptr && expr->lambda->captureFree;
      const bool implicitCaptures =
          !captureFree && expr->lambda != nullptr &&
          expr->lambda->captureList.empty();
      const bool hasGenerics =
          expr->lambda != nullptr && !expr->lambda->generics.empty();
      const bool concreteGeneric =
          hasGenerics && expr->lambda->concreteLowering;
      const bool generic = hasGenerics && !concreteGeneric;
      // A generic lambda lowers to a C++20 generic lambda: a closure type whose
      // `operator()` is a template. The capture fields stay concrete, while the
      // type parameters are only used by parameters, the return type and
      // locals. The language is monomorphic per use; C++ instantiates exactly
      // the specializations the program asks for. When a parameter is
      // determined only by the target return type C++ cannot deduce it, so the
      // single inferred specialization is emitted as a concrete closure.
      const std::set<std::string> savedTypeParams = typeParams_;
      const std::set<std::string> savedConcreteTypeParams =
          concreteTypeParams_;
      if (generic) {
        for (const GenericParam& param : expr->lambda->generics) {
          typeParams_.insert(param.name);
        }
      } else if (concreteGeneric) {
        for (const GenericParam& param : expr->lambda->generics) {
          concreteTypeParams_.insert(param.name);
        }
      }
      // A lambda with no effective captures lowers to a capture-free thunk, so
      // it can decay to a raw function pointer. `[=]` would block that even
      // when no name is captured, hence the explicit empty list.
      const std::string captures =
          captureFree ? "[]"
                      : (!implicitCaptures ? expr->lambda->captureList : "[=]");
      out_ << captures;
      if (generic) {
        out_ << '<';
        for (std::size_t i = 0; i < expr->lambda->generics.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          out_ << "typename "
               << sanitize(expr->lambda->generics[i].name);
        }
        out_ << '>';
        std::string requirements;
        for (const GenericParam& param : expr->lambda->generics) {
          if (param.bound == nullptr) {
            continue;
          }
          const std::string name = sanitize(param.name);
          std::string condition;
          const Type* resolvedBound = param.bound->resolved;
          if (resolvedBound != nullptr &&
              resolvedBound->kind == TypeKind::Int) {
            condition = "std::is_integral_v<" + name + ">";
          } else if (param.bound->kind == TypeExprKind::Named) {
            condition = "std::is_base_of_v<" +
                        typeToString(param.bound.get()) + ", " + name + ">";
          }
          if (!condition.empty()) {
            if (!requirements.empty()) {
              requirements += " && ";
            }
            requirements += condition;
          }
        }
        if (!requirements.empty()) {
          out_ << " requires (" << requirements << ")";
        }
      }
      out_ << '(';
      if (expr->lambda != nullptr) {
        for (std::size_t i = 0; i < expr->lambda->params.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          out_ << typeToString(expr->lambda->params[i].type.get()) << ' '
               << sanitize(expr->lambda->params[i].name);
        }
      }
      out_ << ')';
      if (implicitCaptures) {
        // An omitted capture list copies by value and the copy is mutable.
        out_ << " mutable";
      }
      // Lambda parameters shadow class fields and enclosing locals inside the
      // body, exactly like ordinary function parameters.
      locals_.emplace_back();
      if (expr->lambda != nullptr) {
        for (const Param& param : expr->lambda->params) {
          locals_.back().insert(param.name);
        }
      }
      out_ << " -> ";
      if (expr->lambda != nullptr) {
        out_ << typeToString(expr->lambda->returnType.get());
        out_ << " {";
        if (expr->lambda->bodyExpr != nullptr) {
          out_ << " return ";
          emitExpr(expr->lambda->bodyExpr.get());
          out_ << ';';
        } else if (expr->lambda->body != nullptr) {
          emitStmt(expr->lambda->body.get());
        }
        out_ << '}';
      } else {
        out_ << "void {}";
      }
      locals_.pop_back();
      if (generic) {
        typeParams_ = savedTypeParams;
      } else if (concreteGeneric) {
        concreteTypeParams_ = savedConcreteTypeParams;
      }
      return;
    }
    case ExprKind::ArrayLit:
      out_ << '{';
      for (std::size_t i = 0; i < expr->args.size(); ++i) {
        if (i != 0) {
          out_ << ", ";
        }
        emitExpr(expr->args[i].get());
      }
      out_ << '}';
      return;
    case ExprKind::Assign:
      if (expr->lhs != nullptr && expr->lhs->kind == ExprKind::Member &&
          expr->lhs->lhs != nullptr &&
          expr->lhs->lhs->kind == ExprKind::Name &&
          smartLocals_.count(expr->lhs->lhs->name) != 0) {
        out_ << '(' << sanitize(expr->lhs->lhs->name) << "->"
             << sanitize(expr->lhs->name) << ' ' << expr->op << ' ';
        emitExpr(expr->rhs.get());
        out_ << ')';
        return;
      }
      if (expr->lhs != nullptr && expr->lhs->kind == ExprKind::Member &&
          expr->lhs->lhs != nullptr) {
        const Decl* owner = proxyOwner(expr->lhs->lhs.get());
        if (owner != nullptr && isProxyField(owner, expr->lhs->name)) {
          const Decl* runtimeSet = proxyInstanceTrap(owner, "Set");
          if (runtimeSet != nullptr) {
            const bool isPointer =
                (expr->lhs->lhs->resolvedType != nullptr &&
                 expr->lhs->lhs->resolvedType->kind == TypeKind::Pointer) ||
                expr->lhs->lhs->kind == ExprKind::This;
            out_ << "([&]() { auto&& __self = ";
            emitExpr(expr->lhs->lhs.get());
            out_ << "; auto __value = ";
            emitExpr(expr->rhs.get());
            out_ << "; " << sanitize(owner->proxyHandler)
                 << "& __proxy = coord_rt::proxyHandler<"
                 << sanitize(owner->proxyHandler) << ">((const void*)";
            if (isPointer) {
              out_ << "__self";
            } else {
              out_ << "&__self";
            }
            out_ << "); __proxy." << sanitize(runtimeSet->name) << '(';
            if (!runtimeSet->params.empty()) {
              out_ << "__value";
            }
            out_ << "); __self" << (isPointer ? "->" : ".")
                 << sanitize(expr->lhs->name)
                 << " = std::move(__value); }())";
            return;
          }
          const Decl* setTrap = proxyTrap(owner, "Set");
          if (setTrap != nullptr) {
            out_ << '(' << trapCallName(owner, *setTrap) << '(';
            if (setTrap->params.size() == 1) {
              emitExpr(expr->rhs.get());
            }
            out_ << "), ";
          } else {
            out_ << '(';
          }
          emitExpr(expr->lhs->lhs.get());
          out_ << '.' << sanitize(expr->lhs->name) << ' ' << expr->op << ' ';
          emitExpr(expr->rhs.get());
          out_ << ')';
          return;
        }
      }
      if (expr->lhs != nullptr && expr->lhs->kind == ExprKind::Name &&
          expr->rhs != nullptr && expr->rhs->kind == ExprKind::Call &&
          expr->rhs->lhs != nullptr &&
          expr->rhs->lhs->kind == ExprKind::Name) {
        const Decl* field = fieldOf(currentClassDecl_, expr->lhs->name);
        if (field != nullptr && (field->isUnique || field->isShare)) {
          out_ << '(' << sanitize(expr->lhs->name) << " = "
               << (field->isUnique ? "std::make_unique<"
                                   : "coord_rt::makeShared<")
               << sanitize(expr->rhs->lhs->name) << ">(";
          for (std::size_t i = 0; i < expr->rhs->args.size(); ++i) {
            if (i != 0) {
              out_ << ", ";
            }
            emitExpr(expr->rhs->args[i].get());
          }
          out_ << "))";
          return;
        }
      }
      if (expr->lhs != nullptr && expr->rhs != nullptr &&
          expr->lhs->resolvedType != nullptr &&
          expr->rhs->resolvedType != nullptr &&
          expr->lhs->resolvedType->kind == TypeKind::Int &&
          expr->rhs->resolvedType->kind == TypeKind::Int &&
          (expr->op == "+=" || expr->op == "-=" || expr->op == "*=" ||
           expr->op == "/=" || expr->op == "%=")) {
        out_ << "coord_rt::checked"
             << (expr->op == "+=" ? "Add" : expr->op == "-=" ? "Sub"
                                  : expr->op == "*=" ? "Mul"
                                  : expr->op == "/=" ? "Div"
                                                   : "Mod")
             << "Assign(";
        emitExpr(expr->lhs.get());
        out_ << ", ";
        emitExpr(expr->rhs.get());
        out_ << ", \"integer overflow\")";
        return;
      }
      out_ << '(';
      emitExpr(expr->lhs.get());
      out_ << ' ' << expr->op << ' ';
      emitExpr(expr->rhs.get());
      out_ << ')';
      return;
    case ExprKind::Call: {
      if (emitProxyQuery(expr)) {
        return;
      }
      const Expr* callee = expr->lhs.get();
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->isNumeric()) {
        Type* receiver = callee->lhs->resolvedType;
        const std::string& method = callee->name;
        const auto emitNumericArgument = [&](std::size_t index) {
          const Expr* argument =
              index < expr->args.size() ? expr->args[index].get() : nullptr;
          if (argument != nullptr && argument->resolvedType != nullptr &&
              argument->resolvedType->kind == TypeKind::Fix) {
            emitExpr(argument);
            out_ << ".toFloat()";
          } else {
            emitExpr(argument);
          }
        };
        const auto emitDoubleArgument = [&](std::size_t index) {
          const Expr* argument =
              index < expr->args.size() ? expr->args[index].get() : nullptr;
          if (argument != nullptr && argument->resolvedType != nullptr &&
              argument->resolvedType->kind == TypeKind::Fix) {
            emitExpr(argument);
            out_ << ".toFloat()";
          } else if (argument != nullptr &&
                     argument->resolvedType != nullptr &&
                     argument->resolvedType->kind == TypeKind::Int) {
            out_ << "static_cast<double>(";
            emitExpr(argument);
            out_ << ')';
          } else {
            emitExpr(argument);
          }
        };
        if (receiver->kind == TypeKind::Fix) {
          if (method == "absolute" || method == "magnitude" ||
              method == "negative") {
            out_ << '(';
            emitExpr(callee->lhs.get());
            out_ << ")." << method << "()";
            return;
          }
          if (method == "logarithmAsExponential") {
            out_ << "coord_rt::fixLogAsExponential<" << receiver->power << ", "
                 << receiver->radix << ", " << receiver->length << ">(";
            emitExpr(callee->lhs.get());
            out_ << ')';
            return;
          }
          if (method == "powerAsBase" || method == "powerAsExponential" ||
              method == "logarithmAsBase") {
            out_ << "coord_rt::fix"
                 << (method == "powerAsBase"
                         ? "PowAsBase"
                         : method == "powerAsExponential" ? "PowAsExponential"
                                                          : "LogAsBase")
                 << '<' << receiver->power << ", " << receiver->radix << ", "
                 << receiver->length << ">(";
            emitExpr(callee->lhs.get());
            out_ << ", ";
            if (!expr->args.empty()) {
              emitExpr(expr->args[0].get());
            }
            out_ << ')';
            return;
          }
        } else if (receiver->kind == TypeKind::Int) {
          if (method == "absolute" || method == "magnitude") {
            out_ << "coord_rt::integerAbsolute(";
            emitExpr(callee->lhs.get());
            out_ << ')';
            return;
          }
          if (method == "negative") {
            out_ << "coord_rt::integerNegative(";
            emitExpr(callee->lhs.get());
            out_ << ')';
            return;
          }
          if (method == "logarithmAsExponential") {
            out_ << "coord_rt::integerLogAsExponential(";
            emitExpr(callee->lhs.get());
            out_ << ')';
            return;
          }
          if (method == "powerAsBase" || method == "powerAsExponential" ||
              method == "logarithmAsBase") {
            out_ << "coord_rt::integer"
                 << (method == "powerAsBase"
                         ? "PowerAsBase"
                         : method == "powerAsExponential"
                               ? "PowerAsExponential"
                               : "LogAsBase")
                 << '(';
            emitExpr(callee->lhs.get());
            out_ << ", ";
            if (!expr->args.empty()) {
              emitNumericArgument(0);
            }
            out_ << ')';
            return;
          }
        } else if (receiver->kind == TypeKind::Float) {
          if (method == "absolute" || method == "magnitude") {
            out_ << "std::fabs(";
            emitExpr(callee->lhs.get());
            out_ << ')';
            return;
          }
          if (method == "negative") {
            out_ << "(-";
            emitExpr(callee->lhs.get());
            out_ << ')';
            return;
          }
          if (method == "powerAsBase") {
            out_ << "std::pow(";
            emitExpr(callee->lhs.get());
            out_ << ", ";
            emitDoubleArgument(0);
            out_ << ')';
            return;
          }
          if (method == "powerAsExponential") {
            // The receiver is the exponent: result = base^receiver.
            out_ << "std::pow(";
            emitDoubleArgument(0);
            out_ << ", ";
            emitExpr(callee->lhs.get());
            out_ << ')';
            return;
          }
          if (method == "logarithmAsBase") {
            out_ << "(std::log(";
            emitExpr(callee->lhs.get());
            out_ << ") / std::log(";
            emitDoubleArgument(0);
            out_ << "))";
            return;
          }
          if (method == "logarithmAsExponential") {
            out_ << "std::log(";
            emitExpr(callee->lhs.get());
            out_ << ')';
            return;
          }
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          (callee->name == "Thread" || callee->name == "ScopedThread")) {
        out_ << (callee->name == "ScopedThread" ? "std::jthread("
                                                : "std::thread(");
        for (std::size_t i = 0; i < expr->args.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          emitExpr(expr->args[i].get());
        }
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "hardwareConcurrency") {
        out_ << "static_cast<std::int64_t>(std::thread::hardware_concurrency())";
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "ScopedLock") {
        out_ << "std::lock_guard<std::mutex>(";
        for (std::size_t i = 0; i < expr->args.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          emitExpr(expr->args[i].get());
        }
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "Atomic") {
        out_ << "std::atomic<std::int64_t>(";
        for (std::size_t i = 0; i < expr->args.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          emitExpr(expr->args[i].get());
        }
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Atomic &&
          callee->name == "fetchSub") {
        emitExpr(callee->lhs.get());
        out_ << ".fetch_sub(";
        for (std::size_t i = 0; i < expr->args.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          emitExpr(expr->args[i].get());
        }
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Atomic &&
          callee->name == "compareExchange") {
        out_ << "([&]() { auto __expected = ";
        emitExpr(expr->args.empty() ? nullptr : expr->args[0].get());
        out_ << "; return ";
        emitExpr(callee->lhs.get());
        out_ << ".compare_exchange_strong(__expected, ";
        emitExpr(expr->args.size() > 1 ? expr->args[1].get() : nullptr);
        out_ << "); }())";
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Atomic &&
          callee->name == "fetchAdd") {
        emitExpr(callee->lhs.get());
        out_ << ".fetch_add(";
        for (std::size_t i = 0; i < expr->args.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          emitExpr(expr->args[i].get());
        }
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name) {
        const std::string& builtin = callee->name;
        if (builtin == "readFile" || builtin == "writeFile" ||
            builtin == "fileExists" || builtin == "deleteFile" ||
            builtin == "timeMillis" || builtin == "sleepMillis" ||
            builtin == "operatingSystem" || builtin == "architecture" ||
            builtin == "targetTriple" || builtin == "pathSeparator" ||
            builtin == "lineSeparator" || builtin == "executableSuffix" ||
            builtin == "currentDirectory" || builtin == "temporaryDirectory" ||
            builtin == "homeDirectory" || builtin == "environment" ||
            builtin == "setEnvironment" || builtin == "pathJoin" ||
            builtin == "pathFileName" || builtin == "pathParent" ||
            builtin == "pathExtension" || builtin == "pathIsAbsolute" ||
            builtin == "pathNormalize" || builtin == "pathExists" ||
            builtin == "createDirectory" || builtin == "createDirectories" ||
            builtin == "deleteDirectory" || builtin == "listDirectory") {
          out_ << "coord_rt::" << builtin << '(';
          for (std::size_t i = 0; i < expr->args.size(); ++i) {
            if (i != 0) {
              out_ << ", ";
            }
            emitExpr(expr->args[i].get());
          }
          out_ << ')';
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->name == "getClass" && expr->args.empty()) {
        const std::string typeName =
            callee->lhs != nullptr && callee->lhs->resolvedType != nullptr
                ? callee->lhs->resolvedType->name
                : "Object";
        out_ << "Class{\"" << typeName << "\"}";
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          expr->args.empty() &&
          (callee->name == "getSuperClass" ||
           callee->name == "getSupperClass")) {
        out_ << "Class{\"Object\"}";
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          expr->args.empty() &&
          (callee->name == "getDescription" ||
           callee->name == "getDescriptor")) {
        if (callee->name == "getDescription") {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").name";
          return;
        }
        Type* owner = callee->lhs != nullptr ? callee->lhs->resolvedType
                                             : nullptr;
        if (owner != nullptr && owner->name == "Class" &&
            callee->lhs->kind == ExprKind::Call &&
            callee->lhs->lhs != nullptr &&
            callee->lhs->lhs->kind == ExprKind::Member &&
            callee->lhs->lhs->name == "getClass") {
          owner = callee->lhs->lhs->lhs != nullptr
                      ? callee->lhs->lhs->lhs->resolvedType
                      : nullptr;
        }
        if (owner != nullptr && owner->name == "Class") {
          out_ << "Descriptor{(";
          emitExpr(callee->lhs.get());
          out_ << ").name, {}, {}}";
        } else if (owner != nullptr && owner->decl != nullptr) {
          out_ << "Descriptor{\"" << owner->name << "\", {";
          for (std::size_t i = 0; i < owner->fields.size(); ++i) {
            if (i != 0) out_ << ", ";
            out_ << '"' << owner->fields[i].name << '"';
          }
          out_ << "}, {";
          for (std::size_t i = 0; i < owner->fields.size(); ++i) {
            if (i != 0) out_ << ", ";
            out_ << '"' << owner->fields[i].type->name << '"';
          }
          out_ << "}, {";
          for (std::size_t i = 0; i < owner->fields.size(); ++i) {
            if (i != 0) out_ << ", ";
            int mask = 0;
            if (owner->fields[i].access == Access::Public) mask |= 1;
            if (owner->fields[i].access == Access::Private) mask |= 2;
            if (owner->fields[i].access == Access::Protected) mask |= 4;
            out_ << mask;
          }
          out_ << "}, {";
          for (std::size_t i = 0; i < owner->methods.size(); ++i) {
            if (i != 0) out_ << ", ";
            out_ << '"' << owner->methods[i].name << '"';
          }
          out_ << "}, {";
          for (std::size_t i = 0; i < owner->methods.size(); ++i) {
            if (i != 0) out_ << ", ";
            out_ << '"'
                 << (owner->methods[i].returnType != nullptr
                         ? owner->methods[i].returnType->name
                         : "void")
                 << '"';
          }
          out_ << "}, {";
          for (std::size_t i = 0; i < owner->methods.size(); ++i) {
            if (i != 0) out_ << ", ";
            out_ << owner->methods[i].paramTypes.size();
          }
          out_ << "}, {";
          for (std::size_t i = 0; i < owner->methods.size(); ++i) {
            if (i != 0) out_ << ", ";
            out_ << '"';
            for (std::size_t j = 0; j < owner->methods[i].paramTypes.size();
                 ++j) {
              if (j != 0) out_ << ',';
              out_ << owner->methods[i].paramTypes[j]->name;
            }
            out_ << '"';
          }
          out_ << "}, {";
          for (std::size_t i = 0; i < owner->methods.size(); ++i) {
            if (i != 0) out_ << ", ";
            int mask = 0;
            if (owner->methods[i].access == Access::Public) mask |= 1;
            if (owner->methods[i].access == Access::Private) mask |= 2;
            if (owner->methods[i].access == Access::Protected) mask |= 4;
            if (owner->methods[i].isVirtual) mask |= 32;
            if (owner->methods[i].isFinal) mask |= 16;
            out_ << mask;
          }
          out_ << "}, {";
          for (std::size_t i = 0; i < owner->methods.size(); ++i) {
            if (i != 0) out_ << ", ";
            std::string doc;
            if (owner->decl != nullptr) {
              for (const auto& member : owner->decl->members) {
                if (member->name == owner->methods[i].name) {
                  doc = member->doc;
                  break;
                }
              }
            }
            out_ << '"';
            for (char c : doc) {
              if (c == '\n' || c == '\r') continue;
              if (c == '"' || c == '\\') out_ << '\\';
              out_ << c;
            }
            out_ << '"';
          }
          out_ << "}, \"";
          if (owner->decl != nullptr) {
            for (char c : owner->decl->doc) {
              if (c == '\n' || c == '\r') {
                continue;
              } else if (c == '"' || c == '\\') {
                out_ << '\\' << c;
              } else {
                out_ << c;
              }
            }
          }
          out_ << "\", {";
          if (owner->base != nullptr && owner->base->name != "class" &&
              owner->base->name != "Object") {
            out_ << '"' << owner->base->name << '"';
          }
          for (std::size_t i = 0; i < owner->interfaces.size(); ++i) {
            if (i != 0 || (owner->base != nullptr &&
                           owner->base->name != "class" &&
                           owner->base->name != "Object")) {
              out_ << ", ";
            }
            out_ << '"' << owner->interfaces[i]->name << '"';
          }
          out_ << "}}";
        } else {
          out_ << "Descriptor{(";
          emitExpr(callee->lhs.get());
          out_ << ").name, {}, {}, {}, {}, {}, {}, {}, {}, {}}";
        }
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->kind == ExprKind::Name) {
        const auto smart = smartLocals_.find(callee->lhs->name);
        if (smart != smartLocals_.end() && (smart->second & 4) != 0) {
          const std::string& name = callee->name;
          if (name == "isPresent") {
            out_ << "((" << sanitize(callee->lhs->name) << ") != nullptr)";
            return;
          }
          if (name == "isEmpty") {
            out_ << "((" << sanitize(callee->lhs->name) << ") == nullptr)";
            return;
          }
          if (name == "get") {
            out_ << "(*" << sanitize(callee->lhs->name) << ")";
            return;
          }
          if (name == "orElse" && expr->args.size() == 1) {
            out_ << "((" << sanitize(callee->lhs->name)
                 << ") != nullptr ? (*" << sanitize(callee->lhs->name)
                 << ") : (";
            emitExpr(expr->args[0].get());
            out_ << "))";
            return;
          }
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Reflector) {
        Type* target = callee->lhs->resolvedType->alternatives.empty()
                           ? nullptr
                           : callee->lhs->resolvedType->alternatives[0];
        if (target == nullptr || target->decl == nullptr) {
          out_ << "0";
          return;
        }
        const descriptor::Declaration* info = nullptr;
        for (const auto& candidate : descriptors_) {
          if (candidate.origin == target->decl) {
            info = &candidate;
            break;
          }
        }
        if (info == nullptr) {
          out_ << "0";
          return;
        }
        const std::string& method = callee->name;
        if (method == "name") {
          out_ << "std::string(\"" << escapeString(info->name) << "\")";
          return;
        }
        if (method == "kind") {
          out_ << "std::string(\"" << escapeString(info->kind) << "\")";
          return;
        }
        if (method == "annotationCount") {
          out_ << info->annotations.size();
          return;
        }
        if (method == "fieldCount") {
          out_ << info->fields.size();
          return;
        }
        if (method == "methodCount") {
          out_ << info->methods.size();
          return;
        }
        if (method == "fieldName" || method == "fieldType") {
          std::string value;
          const std::int64_t index = expr->args[0]->intValue;
          if (index >= 0 &&
              static_cast<std::size_t>(index) < info->fields.size()) {
            const descriptor::Field& field =
                info->fields[static_cast<std::size_t>(index)];
            value = method == "fieldName" ? field.name : field.type;
          }
          out_ << "std::string(\"" << escapeString(value) << "\")";
          return;
        }
        if (method == "methodName" || method == "methodReturnType") {
          std::string value;
          const std::int64_t index = expr->args[0]->intValue;
          if (index >= 0 &&
              static_cast<std::size_t>(index) < info->methods.size()) {
            const descriptor::Method& item =
                info->methods[static_cast<std::size_t>(index)];
            value = method == "methodName" ? item.name : item.returnType;
          }
          out_ << "std::string(\"" << escapeString(value) << "\")";
          return;
        }
        if (method == "methodParamCount") {
          const std::int64_t index = expr->args[0]->intValue;
          if (index >= 0 &&
              static_cast<std::size_t>(index) < info->methods.size()) {
            out_ << info->methods[static_cast<std::size_t>(index)]
                        .parameterTypes.size();
          } else {
            out_ << 0;
          }
          return;
        }
        if (method == "methodParamType") {
          std::string value;
          const std::int64_t methodIndex = expr->args[0]->intValue;
          const std::int64_t paramIndex = expr->args[1]->intValue;
          if (methodIndex >= 0 &&
              static_cast<std::size_t>(methodIndex) < info->methods.size()) {
            const descriptor::Method& item =
                info->methods[static_cast<std::size_t>(methodIndex)];
            if (paramIndex >= 0 &&
                static_cast<std::size_t>(paramIndex) <
                    item.parameterTypes.size()) {
              value = item.parameterTypes[static_cast<std::size_t>(paramIndex)];
            }
          }
          out_ << "std::string(\"" << escapeString(value) << "\")";
          return;
        }
        if (method == "annotationName") {
          std::string value;
          const std::int64_t index = expr->args[0]->intValue;
          if (index >= 0 &&
              static_cast<std::size_t>(index) < info->annotations.size()) {
            value = info->annotations[static_cast<std::size_t>(index)];
          }
          out_ << "std::string(\"" << escapeString(value) << "\")";
          return;
        }
        if (method == "hasAnnotation" && expr->args.size() == 1 &&
            expr->args[0]->kind == ExprKind::StringLit) {
          bool found = false;
          for (const std::string& annotation : info->annotations) {
            if (annotation == expr->args[0]->stringValue) {
              found = true;
            }
          }
          out_ << (found ? "true" : "false");
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Name) {
        const Decl* invocationTarget = nullptr;
        for (const auto& decl : module_.decls) {
          if (decl->kind == DeclKind::Function &&
              decl->name == callee->name && decl->isInvocation) {
            invocationTarget = decl.get();
            break;
          }
        }
        if (invocationTarget != nullptr) {
          const bool isVoid = invocationTarget->type == nullptr ||
                              invocationTarget->type->name == "void";
          struct InvocationInfo {
            const Decl* before = nullptr;
            const Decl* after = nullptr;
            std::string name;
          };
          std::vector<InvocationInfo> infos;
          bool beforeArgs = false;
          bool afterResult = false;
          for (const std::string& handlerName :
               invocationTarget->invocationHandlers) {
            const Decl* handlerDecl = nullptr;
            for (const auto& candidate : module_.decls) {
              if (candidate->kind == DeclKind::Class &&
                  candidate->name == handlerName) {
                handlerDecl = candidate.get();
                break;
              }
            }
            if (handlerDecl == nullptr) {
              continue;
            }
            InvocationInfo info;
            info.name = sanitize(handlerName);
            for (const auto& member : handlerDecl->members) {
              if (member->kind != DeclKind::Method) {
                continue;
              }
              if (member->name == "before") {
                info.before = member.get();
                if (!member->params.empty()) {
                  beforeArgs = true;
                }
              } else if (member->name == "after") {
                info.after = member.get();
                if (!member->params.empty()) {
                  afterResult = true;
                }
              }
            }
            infos.push_back(std::move(info));
          }
          out_ << "([&]() { ";
          for (std::size_t i = 0; i < infos.size(); ++i) {
            out_ << infos[i].name << " __invocation" << i << "; ";
          }
          if (beforeArgs) {
            for (std::size_t i = 0; i < expr->args.size(); ++i) {
              out_ << "auto __arg" << i << " = ";
              emitExpr(expr->args[i].get());
              out_ << "; ";
            }
          }
          for (std::size_t i = 0; i < infos.size(); ++i) {
            if (infos[i].before == nullptr) {
              continue;
            }
            out_ << "__invocation" << i << ".before(";
            if (!infos[i].before->params.empty()) {
              for (std::size_t j = 0; j < expr->args.size(); ++j) {
                if (j != 0) {
                  out_ << ", ";
                }
                out_ << "__arg" << j;
              }
            }
            out_ << "); ";
          }
          const auto emitCallArgs = [&]() {
            for (std::size_t i = 0; i < expr->args.size(); ++i) {
              if (i != 0) {
                out_ << ", ";
              }
              if (beforeArgs) {
                out_ << "__arg" << i;
              } else {
                emitExpr(expr->args[i].get());
              }
            }
          };
          if (isVoid) {
            out_ << sanitize(callee->name) << '(';
            emitCallArgs();
            out_ << "); ";
            for (std::size_t i = infos.size(); i > 0; --i) {
              if (infos[i - 1].after != nullptr) {
                out_ << "__invocation" << (i - 1) << ".after(); ";
              }
            }
            out_ << "}())";
          } else {
            out_ << "auto __result = " << sanitize(callee->name) << '(';
            emitCallArgs();
            out_ << "); ";
            for (std::size_t i = infos.size(); i > 0; --i) {
              if (infos[i - 1].after == nullptr) {
                continue;
              }
              out_ << "__invocation" << (i - 1) << ".after(";
              if (afterResult && !infos[i - 1].after->params.empty()) {
                out_ << "__result";
              }
              out_ << "); ";
            }
            out_ << "return __result; }())";
          }
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Class &&
          callee->lhs->resolvedType->decl != nullptr) {
        const Decl* owner = callee->lhs->resolvedType->decl;
        const Decl* methodDecl = nullptr;
        for (const auto& member : owner->members) {
          if (member->kind == DeclKind::Method &&
              member->name == callee->name && member->isInvocation &&
              member->params.size() == expr->args.size()) {
            methodDecl = member.get();
            break;
          }
        }
        const Decl* proxyMethod = expr->proxyCallMethod;
        if (proxyMethod != nullptr && expr->proxyCallHandler != nullptr &&
            expr->proxyCallTrap != nullptr) {
          const Decl* handlerDecl = expr->proxyCallHandler;
          const Decl* trap = expr->proxyCallTrap;
          const Decl* classTrap = proxyInstanceTrap(owner, "Call");
          const Decl* classHandler = nullptr;
          if (classTrap != nullptr) {
            for (const auto& candidate : module_.decls) {
              if (candidate->kind == DeclKind::Class &&
                  candidate->name == owner->proxyHandler) {
                classHandler = candidate.get();
                break;
              }
            }
          }
          const bool isVoid = proxyMethod->type == nullptr ||
                              proxyMethod->type->name == "void";
          const bool arrow = receiverUsesArrow(callee->lhs.get());
          const auto emitTrap = [&](const Decl* handler, const Decl* callTrap,
                                    const char* proxyName) {
            if (handler == nullptr || callTrap == nullptr) {
              return;
            }
            if (handler->kind == DeclKind::Annotation) {
              out_ << trapCallName(handler, *callTrap) << '(';
              if (!callTrap->params.empty()) {
                out_ << '"' << escapeString(proxyMethod->name) << '"';
              }
              out_ << "); ";
              return;
            }
            out_ << sanitize(handler->name) << "& " << proxyName << " = "
                 << "coord_rt::proxyHandler<" << sanitize(handler->name)
                 << ">((const void*)";
            emitProxyTargetKey(callee->lhs.get(), arrow);
            out_ << "); " << proxyName << '.' << sanitize(callTrap->name)
                 << '(';
            if (!callTrap->params.empty()) {
              out_ << '"' << escapeString(proxyMethod->name) << '"';
            }
            out_ << "); ";
          };
          out_ << "([&]() " << (isVoid ? "" : "-> decltype(auto) ")
               << "{ auto&& __self = ";
          emitExpr(callee->lhs.get());
          out_ << "; ";
          // Expansion order is method inside class: the method-level trap is
          // the narrowest target and runs first, then a class-level runtime
          // @Call trap. A class-level compile-time @Call trap is emitted once
          // inside the method body, after this call site transfers control.
          emitTrap(handlerDecl, trap, "__methodProxy");
          emitTrap(classHandler, classTrap, "__classProxy");
          if (isVoid) {
            out_ << "__self" << (arrow ? "->" : ".")
                 << sanitize(callee->name) << '(';
            emitCallArguments(proxyMethod, *expr);
            out_ << "); }())";
          } else {
            out_ << "return __self" << (arrow ? "->" : ".")
                 << sanitize(callee->name) << '(';
            emitCallArguments(proxyMethod, *expr);
            out_ << "); }())";
          }
          return;
        }
        if (owner->isProxy && !owner->proxyHandler.empty()) {
          const Decl* handlerDecl = nullptr;
          for (const auto& candidate : module_.decls) {
            if (candidate->kind == DeclKind::Class &&
                candidate->name == owner->proxyHandler) {
              handlerDecl = candidate.get();
              break;
            }
          }
          const Decl* trap = nullptr;
          if (handlerDecl != nullptr) {
            for (const auto& member : handlerDecl->members) {
              if (member->kind != DeclKind::Method || member->isStatic) {
                continue;
              }
              for (const AnnotationUse& use : member->annotations) {
                if (use.name == "Call") {
                  trap = member.get();
                }
              }
            }
          }
          if (trap != nullptr) {
            const Decl* classMethod = nullptr;
            for (const auto& member : owner->members) {
              if (member->kind == DeclKind::Method &&
                  member->name == callee->name &&
                  member->params.size() == expr->args.size()) {
                classMethod = member.get();
                break;
              }
            }
            const bool isVoid = classMethod == nullptr ||
                                classMethod->type == nullptr ||
                                classMethod->type->name == "void";
            const bool isPointer =
                callee->lhs->resolvedType->kind == TypeKind::Pointer;
            out_ << "([&]() { auto&& __self = ";
            emitExpr(callee->lhs.get());
            out_ << "; " << sanitize(handlerDecl->name)
                 << "& __proxy = coord_rt::proxyHandler<"
                 << sanitize(handlerDecl->name) << ">((const void*)";
            if (isPointer) {
              out_ << "__self";
            } else {
              out_ << "&__self";
            }
            out_ << "); __proxy." << sanitize(trap->name) << '(';
            if (!trap->params.empty()) {
              out_ << '"' << escapeString(callee->name) << '"';
            }
            out_ << "); ";
            if (isVoid) {
              out_ << "__self" << (isPointer ? "->" : ".")
                   << sanitize(callee->name) << '(';
              for (std::size_t i = 0; i < expr->args.size(); ++i) {
                if (i != 0) {
                  out_ << ", ";
                }
                emitExpr(expr->args[i].get());
              }
              out_ << "); }())";
            } else {
              out_ << "auto __result = __self" << (isPointer ? "->" : ".")
                   << sanitize(callee->name) << '(';
              for (std::size_t i = 0; i < expr->args.size(); ++i) {
                if (i != 0) {
                  out_ << ", ";
                }
                emitExpr(expr->args[i].get());
              }
              out_ << "); return __result; }())";
            }
            return;
          }
        }
        if (methodDecl != nullptr) {
          const bool isVoid = methodDecl->type == nullptr ||
                              methodDecl->type->name == "void";
          const bool isPointer =
              callee->lhs->resolvedType->kind == TypeKind::Pointer;
          struct MethodInvocationInfo {
            const Decl* before = nullptr;
            const Decl* after = nullptr;
            std::string name;
          };
          std::vector<MethodInvocationInfo> infos;
          bool beforeArgs = false;
          bool afterResult = false;
          for (const std::string& handlerName :
               methodDecl->invocationHandlers) {
            const Decl* handlerDecl = nullptr;
            for (const auto& candidate : module_.decls) {
              if (candidate->kind == DeclKind::Class &&
                  candidate->name == handlerName) {
                handlerDecl = candidate.get();
                break;
              }
            }
            if (handlerDecl == nullptr) {
              continue;
            }
            MethodInvocationInfo info;
            info.name = sanitize(handlerName);
            for (const auto& member : handlerDecl->members) {
              if (member->kind != DeclKind::Method) {
                continue;
              }
              if (member->name == "before") {
                info.before = member.get();
                if (!member->params.empty()) {
                  beforeArgs = true;
                }
              } else if (member->name == "after") {
                info.after = member.get();
                if (!member->params.empty()) {
                  afterResult = true;
                }
              }
            }
            infos.push_back(std::move(info));
          }
          out_ << "([&]() { auto&& __self = ";
          emitExpr(callee->lhs.get());
          out_ << "; ";
          for (std::size_t i = 0; i < infos.size(); ++i) {
            out_ << infos[i].name << " __invocation" << i << "; ";
          }
          if (beforeArgs) {
            for (std::size_t i = 0; i < expr->args.size(); ++i) {
              out_ << "auto __arg" << i << " = ";
              emitExpr(expr->args[i].get());
              out_ << "; ";
            }
          }
          for (std::size_t i = 0; i < infos.size(); ++i) {
            if (infos[i].before == nullptr) {
              continue;
            }
            out_ << "__invocation" << i << ".before(";
            if (!infos[i].before->params.empty()) {
              for (std::size_t j = 0; j < expr->args.size(); ++j) {
                if (j != 0) {
                  out_ << ", ";
                }
                out_ << "__arg" << j;
              }
            }
            out_ << "); ";
          }
          const auto emitArgs = [&]() {
            for (std::size_t i = 0; i < expr->args.size(); ++i) {
              if (i != 0) {
                out_ << ", ";
              }
              if (beforeArgs) {
                out_ << "__arg" << i;
              } else {
                emitExpr(expr->args[i].get());
              }
            }
          };
          if (isVoid) {
            out_ << "__self" << (isPointer ? "->" : ".")
                 << sanitize(callee->name) << '(';
            emitArgs();
            out_ << "); ";
            for (std::size_t i = infos.size(); i > 0; --i) {
              if (infos[i - 1].after != nullptr) {
                out_ << "__invocation" << (i - 1) << ".after(); ";
              }
            }
            out_ << "}())";
          } else {
            out_ << "auto __result = __self" << (isPointer ? "->" : ".")
                 << sanitize(callee->name) << '(';
            emitArgs();
            out_ << "); ";
            for (std::size_t i = infos.size(); i > 0; --i) {
              if (infos[i - 1].after == nullptr) {
                continue;
              }
              out_ << "__invocation" << (i - 1) << ".after(";
              if (afterResult && !infos[i - 1].after->params.empty()) {
                out_ << "__result";
              }
              out_ << "); ";
            }
            out_ << "return __result; }())";
          }
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          (callee->name == "runtimeFieldCount" ||
           callee->name == "runtimeMethodCount" ||
           callee->name == "runtimeBase" ||
           callee->name == "runtimeFieldName" ||
           callee->name == "runtimeMethodName" ||
           callee->name == "runtimeFieldType" ||
           callee->name == "runtimeMethodType" ||
           callee->name == "runtimeHasMember")) {
        out_ << "coord_meta::" << callee->name << '(';
        for (std::size_t i = 0; i < expr->args.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          emitExpr(expr->args[i].get());
        }
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "runtimeAnnotationValue" &&
          expr->args.size() == 2) {
        out_ << "coord_meta::annotationValue(";
        emitExpr(expr->args[0].get());
        out_ << ", ";
        emitExpr(expr->args[1].get());
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "hasRuntimeAnnotation" &&
          expr->args.size() == 2) {
        out_ << "coord_meta::hasAnnotation(";
        emitExpr(expr->args[0].get());
        out_ << ", ";
        emitExpr(expr->args[1].get());
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "assert" && expr->args.size() == 1) {
        out_ << "coord_rt::check(";
        emitExpr(expr->args[0].get());
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "assertTrue" && expr->args.size() == 1) {
        out_ << "coord_rt::check(";
        emitExpr(expr->args[0].get());
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "assertFalse" && expr->args.size() == 1) {
        out_ << "coord_rt::check(!(";
        emitExpr(expr->args[0].get());
        out_ << "))";
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "assertEq" && expr->args.size() == 2) {
        out_ << "coord_rt::checkEq(";
        emitExpr(expr->args[0].get());
        out_ << ", ";
        emitExpr(expr->args[1].get());
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Set) {
        const std::string& name = callee->name;
        if (name == "add" && expr->args.size() == 1) {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").insert(";
          emitExpr(expr->args[0].get());
          out_ << ')';
          return;
        }
        if (name == "contains" && expr->args.size() == 1) {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ").find(";
          emitExpr(expr->args[0].get());
          out_ << ") != (";
          emitExpr(callee->lhs.get());
          out_ << ").end())";
          return;
        }
        if (name == "remove" && expr->args.size() == 1) {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").erase(";
          emitExpr(expr->args[0].get());
          out_ << ')';
          return;
        }
        if (name == "length") {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").size()";
          return;
        }
        if (name == "isEmpty") {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").empty()";
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Map) {
        const std::string& name = callee->name;
        if ((name == "set" || name == "insert") && expr->args.size() == 2) {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").insert_or_assign(";
          emitExpr(expr->args[0].get());
          out_ << ", ";
          emitExpr(expr->args[1].get());
          out_ << ')';
          return;
        }
        if (name == "get" && expr->args.size() == 1) {
          out_ << "coord_rt::mapFind(";
          emitExpr(callee->lhs.get());
          out_ << ", ";
          emitExpr(expr->args[0].get());
          out_ << ')';
          return;
        }
        if (name == "contains" && expr->args.size() == 1) {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ").find(";
          emitExpr(expr->args[0].get());
          out_ << ") != (";
          emitExpr(callee->lhs.get());
          out_ << ").end())";
          return;
        }
        if (name == "remove" && expr->args.size() == 1) {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").erase(";
          emitExpr(expr->args[0].get());
          out_ << ')';
          return;
        }
        if (name == "length") {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").size()";
          return;
        }
        if (name == "isEmpty") {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").empty()";
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Queue) {
        const std::string& name = callee->name;
        if (name == "view") {
          out_ << "coord_rt::makeArrayView(";
          emitExpr(callee->lhs.get());
          out_ << ')';
          return;
        }
        if ((name == "pushBack" || name == "pushFront") &&
            expr->args.size() == 1) {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ")." << (name == "pushBack" ? "push_back" : "push_front")
               << '(';
          emitExpr(expr->args[0].get());
          out_ << ')';
          return;
        }
        if (name == "popFront") {
          out_ << "coord_rt::queuePopFront(";
          emitExpr(callee->lhs.get());
          out_ << ')';
          return;
        }
        if (name == "popBack") {
          out_ << "coord_rt::queuePopBack(";
          emitExpr(callee->lhs.get());
          out_ << ')';
          return;
        }
        if (name == "length") {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").size()";
          return;
        }
        if (name == "isEmpty") {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").empty()";
          return;
        }
        if (name == "clear") {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").clear()";
          return;
        }
        if (name == "get" || name == "at") {
          out_ << "coord_rt::arrayGet(";
          emitExpr(callee->lhs.get());
          out_ << ", ";
          emitExpr(expr->args[0].get());
          out_ << ')';
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::ArrayView) {
        const std::string& name = callee->name;
        if (name == "get" || name == "at") {
          out_ << "coord_rt::arrayViewGet(";
          emitExpr(callee->lhs.get());
          out_ << ", ";
          emitExpr(expr->args[0].get());
          out_ << ')';
          return;
        }
        if (name == "length") {
          out_ << '(';
          emitExpr(callee->lhs.get());
          out_ << ").size";
          return;
        }
        if (name == "isEmpty") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ").size == 0)";
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->optionalCall) {
        const std::string& name = callee->name;
        if (name == "isPresent") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") != nullptr)";
          return;
        }
        if (name == "isEmpty") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") == nullptr)";
          return;
        }
        if (name == "get") {
          out_ << "coord_rt::optionalAbort(";
          emitExpr(callee->lhs.get());
          out_ << ", \"optional return value is null\")";
          return;
        }
        if (name == "orElse" && expr->args.size() == 1) {
          out_ << "([&]() -> std::remove_reference_t<decltype(*";
          emitExpr(callee->lhs.get());
          out_ << ")> { auto&& __o = ";
          emitExpr(callee->lhs.get());
          out_ << "; return __o ? *__o : (";
          emitExpr(expr->args[0].get());
          out_ << "); }())";
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->optionalField) {
        const std::string& name = callee->name;
        if (name == "isPresent") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") != nullptr)";
          return;
        }
        if (name == "isEmpty") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") == nullptr)";
          return;
        }
        if (name == "get") {
          out_ << "coord_rt::optionalAbort(";
          emitExpr(callee->lhs.get());
          out_ << ", \"optional field is null\")";
          return;
        }
        if (name == "orElse" && expr->args.size() == 1) {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") ? *";
          emitExpr(callee->lhs.get());
          out_ << " : (";
          emitExpr(expr->args[0].get());
          out_ << "))";
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->weakValue) {
        const std::string& name = callee->name;
        if (name == "isPresent") {
          out_ << "(!(";
          emitExpr(callee->lhs.get());
          out_ << ").expired())";
          return;
        }
        if (name == "isEmpty") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ").expired())";
          return;
        }
        if (name == "lock" || name == "upgrade") {
          out_ << "(";
          emitExpr(callee->lhs.get());
          out_ << ").lock()";
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::SharePtr) {
        const std::string& name = callee->name;
        if (name == "isPresent") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") != nullptr)";
          return;
        }
        if (name == "isEmpty") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") == nullptr)";
          return;
        }
        if (name == "get") {
          out_ << "coord_rt::optionalAbort(";
          emitExpr(callee->lhs.get());
          out_ << ", \"weak reference expired\")";
          return;
        }
        if (name == "orElse" && expr->args.size() == 1) {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") ? *";
          emitExpr(callee->lhs.get());
          out_ << " : (";
          emitExpr(expr->args[0].get());
          out_ << "))";
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Pointer) {
        const std::string& name = callee->name;
        if (name == "isPresent") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") != nullptr)";
          return;
        }
        if (name == "isEmpty") {
          out_ << "((";
          emitExpr(callee->lhs.get());
          out_ << ") == nullptr)";
          return;
        }
        if (name == "get") {
          out_ << "coord_rt::optionalAbort(";
          emitExpr(callee->lhs.get());
          out_ << ", \"optional value is null\")";
          return;
        }
        if (name == "orElse" && expr->args.size() == 1) {
          out_ << "coord_rt::optionalOrElse(";
          emitExpr(callee->lhs.get());
          out_ << ", ";
          emitExpr(expr->args[0].get());
          out_ << ')';
          return;
        }
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          (callee->lhs->resolvedType->kind == TypeKind::Mutex ||
           callee->lhs->resolvedType->kind == TypeKind::TimedMutex) &&
          callee->name == "tryLock") {
        emitExpr(callee->lhs.get());
        out_ << ".try_lock()";
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::TimedMutex &&
          callee->name == "tryLockFor" && expr->args.size() == 1) {
        // The runtime helper validates a negative duration before delegating to
        // std::timed_mutex::try_lock_for(std::chrono::milliseconds).
        out_ << "coord_rt::timedLockFor(";
        emitExpr(callee->lhs.get());
        out_ << ", ";
        emitExpr(expr->args[0].get());
        out_ << ")";
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Member &&
          callee->lhs != nullptr && callee->lhs->resolvedType != nullptr &&
          callee->lhs->resolvedType->kind == TypeKind::Function &&
          (callee->name == "apply" || callee->name == "accept" ||
           callee->name == "test" || callee->name == "get" ||
           callee->name == "run" || callee->name == "call")) {
        emitExpr(callee->lhs.get());
        out_ << '(';
        for (std::size_t i = 0; i < expr->args.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          emitExpr(expr->args[i].get());
        }
        out_ << ')';
        return;
      }
      if (callee != nullptr && callee->kind == ExprKind::Name &&
          callee->name == "print") {
        out_ << "coord_rt::print";
      } else {
        emitExpr(callee);
      }
      // A call to a generic top-level function carries the type arguments Sema
      // inferred. They are printed explicitly because a function-typed parameter
      // (`(T) -> R`) places the return type parameter in a non-deduced context
      // for C++ template argument deduction.
      if (!expr->genericArguments.empty()) {
        out_ << '<';
        for (std::size_t i = 0; i < expr->genericArguments.size(); ++i) {
          if (i != 0) {
            out_ << ", ";
          }
          out_ << cppTypeName(expr->genericArguments[i]);
        }
        out_ << '>';
      }
      out_ << '(';
      const Decl* callable = callableOf(callee);
      emitCallArguments(callable, *expr);
      out_ << ')';
      return;
    }
    case ExprKind::Member: {
      if (expr->lhs != nullptr && expr->lhs->kind == ExprKind::Name &&
          module_.importAliases.count(expr->lhs->name) != 0) {
        out_ << sanitize(expr->name);
        return;
      }
      if (expr->optionalAccess && !expr->optionalNarrowed &&
          expr->lhs != nullptr) {
        const std::string member = sanitize(expr->name);
        const auto emitSource = [&]() { emitExpr(expr->lhs.get()); };
        if (expr->lhs->optionalCall) {
          if (expr->proxyPolicy == ProxyPolicy::Abort) {
            out_ << "(coord_rt::optionalAbort(";
            emitSource();
            out_ << ", \"optional return value is null\")." << member
                 << ')';
            return;
          }
          if (expr->proxyPolicy == ProxyPolicy::Skip) {
            out_ << "([&]() -> std::remove_reference_t<decltype(*";
            emitSource();
            out_ << ")> { auto&& __o = ";
            emitSource();
            out_ << "; return __o ? *__o : "
                    "std::remove_reference_t<decltype(*__o)>{}; }()).";
            out_ << member;
            return;
          }
          if (expr->proxyPolicy == ProxyPolicy::Default &&
              expr->optionalDefault != nullptr) {
            out_ << "([&]() -> std::remove_reference_t<decltype(*";
            emitSource();
            out_ << ")> { auto&& __o = ";
            emitSource();
            out_ << "; return __o ? *__o : (";
            emitExpr(expr->optionalDefault);
            out_ << "); }())." << member;
            return;
          }
        }
        if (expr->proxyPolicy == ProxyPolicy::Abort) {
          out_ << "(coord_rt::optionalAbort(";
          emitSource();
          out_ << ", \""
               << escapeString(expr->proxyMessage.empty()
                                   ? "optional value is null"
                                   : expr->proxyMessage)
               << "\")." << member << ')';
          return;
        }
        if (expr->proxyPolicy == ProxyPolicy::Skip) {
          out_ << "((";
          emitSource();
          out_ << ") ? (*";
          emitSource();
          out_ << ") : std::remove_reference_t<decltype(*";
          emitSource();
          out_ << ")>{})." << member;
          return;
        }
        if (expr->proxyPolicy == ProxyPolicy::Default &&
            expr->optionalDefault != nullptr) {
          out_ << "((";
          emitSource();
          out_ << ") ? (*";
          emitSource();
          out_ << ") : (";
          emitExpr(expr->optionalDefault);
          out_ << "))." << member;
          return;
        }
      }
      if (expr->lhs != nullptr && expr->lhs->kind == ExprKind::Name &&
          smartLocals_.count(expr->lhs->name) != 0) {
        out_ << sanitize(expr->lhs->name) << "->"
             << sanitize(expr->name);
        return;
      }
      if (expr->lhs != nullptr && expr->lhs->kind == ExprKind::Name) {
        const Decl* field = fieldOf(currentClassDecl_, expr->lhs->name);
        if (field != nullptr && (field->isUnique || field->isShare)) {
          out_ << sanitize(expr->lhs->name) << "->"
               << sanitize(expr->name);
          return;
        }
        const Param* param =
            paramOf(currentCallable_, expr->lhs->name);
        if (param != nullptr && (param->isUnique || param->isShare)) {
          out_ << sanitize(expr->lhs->name) << "->"
               << sanitize(expr->name);
          return;
        }
      }
      if (expr->lhs != nullptr && expr->lhs->kind == ExprKind::Member) {
        const Expr* inner = expr->lhs.get();
        const Decl* field = nullptr;
        if (inner->lhs != nullptr && inner->lhs->kind == ExprKind::Name) {
          field = fieldOf(currentClassDecl_, inner->lhs->name);
        } else if (inner->lhs != nullptr &&
                   inner->lhs->kind == ExprKind::This) {
          field = fieldOf(currentClassDecl_, inner->name);
        } else if (inner->lhs != nullptr &&
                   inner->lhs->resolvedType != nullptr &&
                   inner->lhs->resolvedType->decl != nullptr) {
          field = fieldOf(inner->lhs->resolvedType->decl, inner->name);
        }
        if (field != nullptr && (field->isUnique || field->isShare)) {
          emitExpr(inner);
          out_ << "->" << sanitize(expr->name);
          return;
        }
      }
      const Decl* owner = proxyOwner(expr->lhs.get());
      if (owner != nullptr && isProxyField(owner, expr->name)) {
        const Decl* runtimeGet = proxyInstanceTrap(owner, "Get");
        if (runtimeGet != nullptr) {
          const bool isPointer =
              (expr->lhs->resolvedType != nullptr &&
               expr->lhs->resolvedType->kind == TypeKind::Pointer) ||
              expr->lhs->kind == ExprKind::This;
          out_ << "([&]() -> decltype(auto) { auto&& __self = ";
          emitExpr(expr->lhs.get());
          out_ << "; " << sanitize(owner->proxyHandler)
               << "& __proxy = coord_rt::proxyHandler<"
               << sanitize(owner->proxyHandler) << ">((const void*)";
          if (isPointer) {
            out_ << "__self";
          } else {
            out_ << "&__self";
          }
          out_ << "); __proxy." << sanitize(runtimeGet->name) << '(';
          if (!runtimeGet->params.empty()) {
            out_ << '"' << escapeString(expr->name) << '"';
          }
          out_ << "); return (__self" << (isPointer ? "->" : ".")
               << sanitize(expr->name) << "); }())";
          return;
        }
      }
      const Decl* getTrap = proxyTrap(owner, "Get");
      if (getTrap != nullptr && isProxyField(owner, expr->name)) {
        out_ << '(' << trapCallName(owner, *getTrap) << '(';
        if (getTrap->params.size() == 1) {
          out_ << '"' << escapeString(expr->name) << '"';
        }
        out_ << "), ";
        emitExpr(expr->lhs.get());
        out_ << '.' << sanitize(expr->name) << ')';
        return;
      }
      if (expr->lhs != nullptr && expr->lhs->kind == ExprKind::Super) {
        out_ << "this->" << currentBase_ << "::" << sanitize(expr->name);
      } else if (expr->resolvedType != nullptr &&
                 expr->resolvedType->kind == TypeKind::Enum &&
                 expr->lhs != nullptr && expr->lhs->kind == ExprKind::Name) {
        out_ << sanitize(expr->lhs->name) << "::" << sanitize(expr->name);
      } else if (expr->lhs != nullptr &&
                 expr->lhs->kind == ExprKind::This) {
        out_ << "this->" << sanitize(expr->name);
      } else {
        emitExpr(expr->lhs.get());
        out_ << '.' << sanitize(expr->name);
      }
      return;
    }
    case ExprKind::Index:
      if (expr->lhs != nullptr && expr->lhs->resolvedType != nullptr &&
          (expr->lhs->resolvedType->kind == TypeKind::Array ||
           expr->lhs->resolvedType->kind == TypeKind::Queue)) {
        out_ << "coord_rt::checkedIndex(";
        emitExpr(expr->lhs.get());
        out_ << ", ";
        emitExpr(expr->rhs.get());
        out_ << ", \"index out of range\")";
        return;
      }
      if (expr->lhs != nullptr && expr->lhs->resolvedType != nullptr &&
          expr->lhs->resolvedType->kind == TypeKind::ArrayView) {
        out_ << "coord_rt::checkedIndexView(";
        emitExpr(expr->lhs.get());
        out_ << ", ";
        emitExpr(expr->rhs.get());
        out_ << ", \"index out of range\")";
        return;
      }
      emitExpr(expr->lhs.get());
      out_ << '[';
      emitExpr(expr->rhs.get());
      out_ << ']';
      return;
  }
}

const Decl* CppEmitter::proxyOwner(const Expr* base) const {
  if (base == nullptr || base->resolvedType == nullptr ||
      base->resolvedType->kind != TypeKind::Class) {
    return nullptr;
  }
  const Decl* decl = base->resolvedType->decl;
  return decl != nullptr && decl->isProxy ? decl : nullptr;
}

const Decl* CppEmitter::proxyTrap(const Decl* owner,
                                  const std::string& annotation) const {
  if (owner == nullptr || owner->proxyHandler.empty()) {
    return nullptr;
  }
  for (const auto& decl : module_.decls) {
    if ((decl->kind != DeclKind::Class &&
         decl->kind != DeclKind::Annotation) ||
        decl->name != owner->proxyHandler) {
      continue;
    }
    for (const auto& member : decl->members) {
      if (member->kind != DeclKind::Method) {
        continue;
      }
      if (decl->kind == DeclKind::Class &&
          (!member->isStatic || member->params.size() > 1)) {
        continue;
      }
      for (const AnnotationUse& use : member->annotations) {
        if (use.name == annotation) {
          return member.get();
        }
      }
    }
  }
  return nullptr;
}

const Decl* CppEmitter::fieldOf(const Decl* owner,
                                const std::string& name) const {
  if (owner == nullptr) {
    return nullptr;
  }
  for (const auto& member : owner->members) {
    if (member->kind == DeclKind::Field && member->name == name) {
      return member.get();
    }
  }
  return nullptr;
}

const Param* CppEmitter::paramOf(const Decl* callable,
                                 const std::string& name) const {
  if (callable == nullptr) {
    return nullptr;
  }
  for (const Param& param : callable->params) {
    if (param.name == name) {
      return &param;
    }
  }
  return nullptr;
}

const Decl* CppEmitter::callableOf(const Expr* callee) const {
  if (callee == nullptr) {
    return nullptr;
  }
  if (callee->kind == ExprKind::Name) {
    for (const auto& decl : module_.decls) {
      if (decl->kind == DeclKind::Function && decl->name == callee->name) {
        return decl.get();
      }
    }
    return nullptr;
  }
  if (callee->kind == ExprKind::Member && callee->lhs != nullptr &&
      callee->lhs->resolvedType != nullptr &&
      callee->lhs->resolvedType->decl != nullptr) {
    const Decl* owner = callee->lhs->resolvedType->decl;
    for (const auto& member : owner->members) {
      if (member->kind == DeclKind::Method &&
          member->name == callee->name) {
        return member.get();
      }
    }
  }
  return nullptr;
}

bool CppEmitter::receiverUsesArrow(const Expr* receiver) const {
  if (receiver == nullptr) {
    return false;
  }
  if (receiver->resolvedType != nullptr &&
      receiver->resolvedType->kind == TypeKind::Pointer) {
    return true;
  }
  if (receiver->kind == ExprKind::Name) {
    if (smartLocals_.count(receiver->name) != 0) {
      return true;
    }
    const Decl* field = fieldOf(currentClassDecl_, receiver->name);
    if (field != nullptr && (field->isUnique || field->isShare)) {
      return true;
    }
    const Param* param = paramOf(currentCallable_, receiver->name);
    return param != nullptr && (param->isUnique || param->isShare);
  }
  if (receiver->kind == ExprKind::Member) {
    const Decl* field = nullptr;
    if (receiver->lhs != nullptr && receiver->lhs->kind == ExprKind::Name) {
      field = fieldOf(currentClassDecl_, receiver->lhs->name);
    } else if (receiver->lhs != nullptr &&
               receiver->lhs->kind == ExprKind::This) {
      field = fieldOf(currentClassDecl_, receiver->name);
    } else if (receiver->lhs != nullptr &&
               receiver->lhs->resolvedType != nullptr &&
               receiver->lhs->resolvedType->decl != nullptr) {
      field = fieldOf(receiver->lhs->resolvedType->decl, receiver->name);
    }
    return field != nullptr && (field->isUnique || field->isShare);
  }
  return false;
}

void CppEmitter::emitProxyTargetKey(const Expr* receiver, bool arrow) {
  const bool rawPointer =
      receiver != nullptr && receiver->resolvedType != nullptr &&
      receiver->resolvedType->kind == TypeKind::Pointer;
  if (rawPointer) {
    out_ << "__self";
  } else if (arrow) {
    out_ << "__self.get()";
  } else {
    out_ << "&__self";
  }
}

void CppEmitter::emitCallArguments(const Decl* callable, const Expr& call) {
  for (std::size_t i = 0; i < call.args.size(); ++i) {
    if (i != 0) {
      out_ << ", ";
    }
    const Param* parameter =
        callable != nullptr && i < callable->params.size()
            ? &callable->params[i]
            : nullptr;
    if (parameter != nullptr && (parameter->isUnique || parameter->isShare) &&
        call.args[i]->kind == ExprKind::Call &&
        call.args[i]->lhs != nullptr &&
        call.args[i]->lhs->kind == ExprKind::Name) {
      out_ << (parameter->isUnique ? "std::make_unique<"
                                   : "coord_rt::makeShared<")
           << sanitize(call.args[i]->lhs->name) << ">(";
      for (std::size_t j = 0; j < call.args[i]->args.size(); ++j) {
        if (j != 0) {
          out_ << ", ";
        }
        emitExpr(call.args[i]->args[j].get());
      }
      out_ << ')';
    } else if (parameter != nullptr &&
               (parameter->isUnique || parameter->isShare) &&
               call.args[i]->kind == ExprKind::Name &&
               smartLocals_.count(call.args[i]->name) != 0) {
      out_ << "std::move(" << sanitize(call.args[i]->name) << ')';
    } else {
      emitExpr(call.args[i].get());
    }
  }
}

bool CppEmitter::proxyRuntime(const Decl* owner) const {
  if (owner == nullptr || owner->proxyHandler.empty()) {
    return false;
  }
  for (const auto& decl : module_.decls) {
    if (decl->kind != DeclKind::Class ||
        decl->name != owner->proxyHandler) {
      continue;
    }
    for (const AnnotationUse& use : decl->annotations) {
      if (use.name == "Retention") {
        return true;
      }
    }
  }
  return false;
}

const Decl* CppEmitter::proxyInstanceTrap(
    const Decl* owner, const std::string& annotation) const {
  if (!proxyRuntime(owner)) {
    return nullptr;
  }
  if (owner == nullptr || owner->proxyHandler.empty()) {
    return nullptr;
  }
  for (const auto& decl : module_.decls) {
    if (decl->kind != DeclKind::Class ||
        decl->name != owner->proxyHandler) {
      continue;
    }
    for (const auto& member : decl->members) {
      if (member->kind != DeclKind::Method || member->isStatic) {
        continue;
      }
      for (const AnnotationUse& use : member->annotations) {
        if (use.name == annotation) {
          return member.get();
        }
      }
    }
  }
  return nullptr;
}

std::string CppEmitter::trapCallName(const Decl* owner,
                                     const Decl& trap) const {
  if (owner == nullptr) {
    return sanitize(trap.name);
  }
  if (owner->kind == DeclKind::Annotation) {
    return sanitize(owner->name) + pascalCase(sanitize(trap.name));
  }
  if (owner->proxyHandler.empty()) {
    return sanitize(owner->name) + "::" + sanitize(trap.name);
  }
  for (const auto& decl : module_.decls) {
    if (decl->name != owner->proxyHandler) {
      continue;
    }
    if (decl->kind == DeclKind::Annotation) {
      return sanitize(decl->name) + pascalCase(sanitize(trap.name));
    }
    return sanitize(decl->name) + "::" + sanitize(trap.name);
  }
  return sanitize(trap.name);
}

bool CppEmitter::isProxyField(const Decl* owner,
                              const std::string& name) const {
  if (owner == nullptr) {
    return false;
  }
  for (const auto& member : owner->members) {
    if (member->kind == DeclKind::Field && member->name == name) {
      return true;
    }
  }
  return false;
}

bool CppEmitter::emitProxyQuery(const Expr* expr) {
  if (expr == nullptr || expr->proxyQuery.empty() || expr->lhs == nullptr ||
      expr->lhs->kind != ExprKind::Member || expr->lhs->lhs == nullptr) {
    return false;
  }
  const Expr* callee = expr->lhs.get();
  const Decl* owner = proxyOwner(callee->lhs.get());
  if (owner == nullptr) {
    return false;
  }
  const std::string& query = expr->proxyQuery;
  const Decl* runtimeTrap = proxyInstanceTrap(owner, query);
  const Decl* compileTrap =
      runtimeTrap != nullptr ? nullptr : proxyTrap(owner, query);
  const bool hasArgument = expr->args.size() == 1;
  const std::string memberName =
      hasArgument && expr->args[0] != nullptr &&
              expr->args[0]->kind == ExprKind::StringLit
          ? expr->args[0]->stringValue
          : std::string();
  const auto emitTrapArgs = [&]() {
    if (hasArgument) {
      out_ << '"' << escapeString(memberName) << '"';
    }
  };
  const auto emitRuntimePreamble = [&]() {
    const bool isPointer =
        (callee->lhs->resolvedType != nullptr &&
         callee->lhs->resolvedType->kind == TypeKind::Pointer) ||
        callee->lhs->kind == ExprKind::This;
    out_ << "([&]() { auto&& __self = ";
    emitExpr(callee->lhs.get());
    out_ << "; " << sanitize(owner->proxyHandler)
         << "& __proxy = coord_rt::proxyHandler<"
         << sanitize(owner->proxyHandler) << ">((const void*)";
    if (isPointer) {
      out_ << "__self";
    } else {
      out_ << "&__self";
    }
    out_ << "); ";
  };

  if (runtimeTrap != nullptr) {
    emitRuntimePreamble();
    if (query == "Delete") {
      out_ << "__proxy." << sanitize(runtimeTrap->name) << '(';
      emitTrapArgs();
      out_ << "); }())";
    } else {
      out_ << "return __proxy." << sanitize(runtimeTrap->name) << '(';
      emitTrapArgs();
      out_ << "); }())";
    }
    return true;
  }
  if (compileTrap != nullptr) {
    out_ << trapCallName(owner, *compileTrap) << '(';
    emitTrapArgs();
    out_ << ')';
    return true;
  }

  // No trap: use the static fallback named by the docs. `@Delete` has no
  // fallback and Sema rejects the call, so only reach it defensively.
  if (query == "Has") {
    const bool present =
        callee->lhs->resolvedType != nullptr &&
        typeHasAccessibleMember(callee->lhs->resolvedType, memberName);
    out_ << (present ? "true" : "false");
    return true;
  }
  if (query == "Keys") {
    out_ << cppTypeName(expr->resolvedType) << '{';
    bool first = true;
    const auto emitKeys = [&](auto&& self, const Type* type) -> void {
      if (type == nullptr) {
        return;
      }
      self(self, type->base);
      for (const FieldInfo& field : type->fields) {
        if (field.access != Access::Public &&
            field.access != Access::Default) {
          continue;
        }
        if (!first) {
          out_ << ", ";
        }
        first = false;
        out_ << '"' << escapeString(field.name) << '"';
      }
    };
    emitKeys(emitKeys, callee->lhs->resolvedType);
    out_ << '}';
    return true;
  }
  if (query == "Describe") {
    const FieldInfo* field =
        callee->lhs->resolvedType != nullptr
            ? findFieldInfo(callee->lhs->resolvedType, memberName)
            : nullptr;
    if (field == nullptr || field->decl == nullptr) {
      out_ << "Field{}";
      return true;
    }
    std::size_t index = 0;
    if (field->owner != nullptr) {
      for (const FieldInfo& candidate : field->owner->fields) {
        if (&candidate == field) {
          break;
        }
        ++index;
      }
    }
    int modifiers = 0;
    if (field->access == Access::Public) {
      modifiers |= 1;
    } else if (field->access == Access::Private) {
      modifiers |= 2;
    } else if (field->access == Access::Protected) {
      modifiers |= 4;
    }
    out_ << "([&]() { Field __member{}; __member.name = \""
         << escapeString(field->name) << "\"; __member.typeName = \""
         << escapeString(field->type != nullptr ? field->type->name
                                                : std::string())
         << "\"; __member.ownerName = \""
         << escapeString(field->owner != nullptr ? field->owner->name
                                                 : owner->name)
         << "\"; __member.index = " << index
         << "; __member.modifiers = " << modifiers << "; return __member; }())";
    return true;
  }
  out_ << "(void)0";
  return true;
}

void CppEmitter::emitAnnotationTraps(const Decl& decl) {
  for (const auto& member : decl.members) {
    if (member->kind != DeclKind::Method || member->body == nullptr) {
      continue;
    }
    std::string trapAnnotation;
    for (const AnnotationUse& use : member->annotations) {
      if (use.name == "Call" || use.name == "Get" || use.name == "Set" ||
          use.name == "Has" || use.name == "Delete" ||
          use.name == "Keys" || use.name == "Describe" ||
          use.name == "Construct" || use.name == "Destructure") {
        trapAnnotation = use.name;
        break;
      }
    }
    if (trapAnnotation.empty()) {
      continue;
    }
    const bool valueTrap = trapAnnotation == "Has" ||
                           trapAnnotation == "Keys" ||
                           trapAnnotation == "Describe";
    if (!valueTrap && member->type != nullptr &&
        member->type->name != "void") {
      continue;
    }
    out_ << "inline ";
    if (member->type != nullptr) {
      out_ << typeToString(member->type.get());
    } else {
      out_ << "void";
    }
    out_ << ' ' << sanitize(decl.name)
         << pascalCase(sanitize(member->name));
    emitParams(member->params);
    out_ << " {\n";
    depth_ = 1;
    locals_.clear();
    locals_.emplace_back();
    for (const Param& param : member->params) {
      locals_.back().insert(param.name);
    }
    const bool previousResult = currentResult_;
    const std::string previousReturnType = currentReturnType_;
    currentResult_ = false;
    currentReturnType_.clear();
    emitBlock(member->body.get());
    currentResult_ = previousResult;
    currentReturnType_ = previousReturnType;
    locals_.pop_back();
    depth_ = 0;
    out_ << "}\n\n";
  }
}

void CppEmitter::emitRuntimeReflectionTables() {
  struct MemberRecord {
    std::string declaration;
    std::string kind;
    std::string name;
    std::string type;
  };
  struct BaseRecord {
    std::string declaration;
    std::string base;
  };
  std::map<std::string, const descriptor::Declaration*> index;
  for (const auto& declaration : descriptors_) {
    index[declaration.name] = &declaration;
  }
  std::vector<MemberRecord> members;
  std::vector<BaseRecord> bases;

  std::function<void(const std::string&, const std::string&,
                     std::set<std::string>&)>
      collect = [&](const std::string& name, const std::string& target,
                    std::set<std::string>& visited) {
        if (!visited.insert(name).second) {
          return;
        }
        const auto found = index.find(name);
        if (found == index.end() || found->second == nullptr) {
          return;
        }
        const descriptor::Declaration& declaration = *found->second;
        if (!declaration.base.empty()) {
          collect(declaration.base, target, visited);
        }
        for (const descriptor::Field& field : declaration.fields) {
          members.push_back(
              MemberRecord{target, "field", field.name, field.type});
        }
        for (const descriptor::Method& method : declaration.methods) {
          members.push_back(
              MemberRecord{target, "method", method.name, method.returnType});
        }
      };

  for (const auto& declaration : descriptors_) {
    if (declaration.kind != "class" && declaration.kind != "interface" &&
        declaration.kind != "annotation" && declaration.kind != "enumerate") {
      continue;
    }
    std::set<std::string> visited;
    collect(declaration.name, declaration.name, visited);
    if (!declaration.base.empty()) {
      bases.push_back(BaseRecord{declaration.name, declaration.base});
    }
  }

  out_ << "namespace coord_meta {\n";
  if (!members.empty()) {
    out_ << "struct MemberRecord {\n";
    out_ << "  const char* declaration;\n";
    out_ << "  const char* kind;\n";
    out_ << "  const char* name;\n";
    out_ << "  const char* type;\n";
    out_ << "};\n";
    out_ << "inline constexpr MemberRecord kRuntimeMembers[] = {\n";
    for (const MemberRecord& member : members) {
      out_ << "  {\"" << escapeString(member.declaration) << "\", \""
           << member.kind << "\", \"" << escapeString(member.name) << "\", \""
           << escapeString(member.type) << "\"},\n";
    }
    out_ << "};\n";
  }
  if (!bases.empty()) {
    out_ << "struct BaseRecord {\n";
    out_ << "  const char* declaration;\n";
    out_ << "  const char* base;\n";
    out_ << "};\n";
    out_ << "inline constexpr BaseRecord kRuntimeBases[] = {\n";
    for (const BaseRecord& base : bases) {
      out_ << "  {\"" << escapeString(base.declaration) << "\", \""
           << escapeString(base.base) << "\"},\n";
    }
    out_ << "};\n";
  }

  const auto emitCount = [&](const char* name, const char* kind) {
    out_ << "inline int " << name << "(const std::string& declaration) {\n";
    if (!members.empty()) {
      out_ << "  int count = 0;\n";
      out_ << "  for (const MemberRecord& member : kRuntimeMembers) {\n";
      out_ << "    if (declaration == member.declaration &&\n";
      out_ << "        std::string(member.kind) == \"" << kind << "\") {\n";
      out_ << "      ++count;\n";
      out_ << "    }\n";
      out_ << "  }\n";
      out_ << "  return count;\n";
    } else {
      out_ << "  (void)declaration;\n";
      out_ << "  return 0;\n";
    }
    out_ << "}\n";
  };
  emitCount("runtimeFieldCount", "field");
  emitCount("runtimeMethodCount", "method");

  const auto emitName = [&](const char* name, const char* kind) {
    out_ << "inline std::string " << name
         << "(const std::string& declaration, int index) {\n";
    if (!members.empty()) {
      out_ << "  int current = 0;\n";
      out_ << "  for (const MemberRecord& member : kRuntimeMembers) {\n";
      out_ << "    if (declaration == member.declaration &&\n";
      out_ << "        std::string(member.kind) == \"" << kind << "\") {\n";
      out_ << "      if (current == index) return member.name;\n";
      out_ << "      ++current;\n";
      out_ << "    }\n";
      out_ << "  }\n";
    } else {
      out_ << "  (void)declaration;\n";
      out_ << "  (void)index;\n";
    }
    out_ << "  return {};\n";
    out_ << "}\n";
  };
  emitName("runtimeFieldName", "field");
  emitName("runtimeMethodName", "method");

  const auto emitType = [&](const char* name, const char* kind) {
    out_ << "inline std::string " << name
         << "(const std::string& declaration, int index) {\n";
    if (!members.empty()) {
      out_ << "  int current = 0;\n";
      out_ << "  for (const MemberRecord& member : kRuntimeMembers) {\n";
      out_ << "    if (declaration == member.declaration &&\n";
      out_ << "        std::string(member.kind) == \"" << kind << "\") {\n";
      out_ << "      if (current == index) return member.type;\n";
      out_ << "      ++current;\n";
      out_ << "    }\n";
      out_ << "  }\n";
    } else {
      out_ << "  (void)declaration;\n";
      out_ << "  (void)index;\n";
    }
    out_ << "  return {};\n";
    out_ << "}\n";
  };
  emitType("runtimeFieldType", "field");
  emitType("runtimeMethodType", "method");

  out_ << "inline bool runtimeHasMember(const std::string& declaration,\n";
  out_ << "                              const std::string& member) {\n";
  if (!members.empty()) {
    out_ << "  for (const MemberRecord& record : kRuntimeMembers) {\n";
    out_ << "    if (declaration == record.declaration &&\n";
    out_ << "        member == record.name) {\n";
    out_ << "      return true;\n";
    out_ << "    }\n";
    out_ << "  }\n";
  } else {
    out_ << "  (void)declaration;\n";
    out_ << "  (void)member;\n";
  }
  out_ << "  return false;\n";
  out_ << "}\n";

  out_ << "inline std::string runtimeBase(const std::string& declaration) {\n";
  if (!bases.empty()) {
    out_ << "  for (const BaseRecord& record : kRuntimeBases) {\n";
    out_ << "    if (declaration == record.declaration) {\n";
    out_ << "      return record.base;\n";
    out_ << "    }\n";
    out_ << "  }\n";
  } else {
    out_ << "  (void)declaration;\n";
  }
  out_ << "  return {};\n";
  out_ << "}\n";
  out_ << "}  // namespace coord_meta\n\n";
}

void CppEmitter::emitRetentionTables() {
  std::set<std::string> retained;
  for (const auto& declaration : descriptors_) {
    if (declaration.kind != "annotation") {
      continue;
    }
    for (const std::string& annotation : declaration.annotations) {
      if (annotation == "Retention") {
        retained.insert(declaration.name);
      }
    }
  }

  struct Record {
    std::string declaration;
    std::string annotation;
    std::string value;
  };
  std::vector<Record> records;
  const auto add = [&](const std::string& path,
                       const std::vector<std::string>& annotations,
                       const std::vector<std::string>& values) {
    for (std::size_t i = 0; i < annotations.size(); ++i) {
      if (annotations[i] == "Retention") {
        continue;
      }
      if (retained.find(annotations[i]) != retained.end()) {
        records.push_back(Record{path, annotations[i],
                                 i < values.size() ? values[i] : ""});
      }
    }
  };

  for (const auto& declaration : descriptors_) {
    add(declaration.name, declaration.annotations,
        declaration.annotationValues);
    for (const descriptor::Field& field : declaration.fields) {
      add(declaration.name + "::" + field.name, field.annotations,
          field.annotationValues);
    }
    for (const descriptor::Method& method : declaration.methods) {
      add(declaration.name + "::" + method.name, method.annotations,
          method.annotationValues);
    }
    for (const descriptor::Variant& variant : declaration.variants) {
      add(declaration.name + "::" + variant.name, variant.annotations,
          variant.annotationValues);
    }
  }
  if (!records.empty()) {
    out_ << "namespace coord_meta {\n";
    out_ << "struct AnnotationRecord {\n";
    out_ << "  const char* declaration;\n";
    out_ << "  const char* annotation;\n";
    out_ << "  const char* value;\n";
    out_ << "};\n";
    out_ << "inline constexpr AnnotationRecord kRetainedAnnotations[] = {\n";
    for (const Record& record : records) {
      out_ << "  {\"" << record.declaration << "\", \"" << record.annotation
           << "\", \"" << escapeString(record.value) << "\"},\n";
    }
    out_ << "};\n";
    out_ << "inline bool hasAnnotation(const std::string& declaration,\n";
    out_ << "                          const std::string& annotation) {\n";
    out_ << "  for (const AnnotationRecord& record : kRetainedAnnotations) {\n";
    out_ << "    if (declaration == record.declaration &&\n";
    out_ << "        annotation == record.annotation) {\n";
    out_ << "      return true;\n";
    out_ << "    }\n";
    out_ << "  }\n";
    out_ << "  return false;\n";
    out_ << "}\n";
    out_ << "inline std::string annotationValue(\n";
    out_ << "    const std::string& declaration,\n";
    out_ << "    const std::string& annotation) {\n";
    out_ << "  for (const AnnotationRecord& record : kRetainedAnnotations) {\n";
    out_ << "    if (declaration == record.declaration &&\n";
    out_ << "        annotation == record.annotation) {\n";
    out_ << "      return record.value;\n";
    out_ << "    }\n";
    out_ << "  }\n";
    out_ << "  return {};\n";
    out_ << "}\n";
    out_ << "}  // namespace coord_meta\n\n";
  } else {
    out_ << "namespace coord_meta {\n";
    out_ << "inline bool hasAnnotation(const std::string&,\n";
    out_ << "                          const std::string&) {\n";
    out_ << "  return false;\n";
    out_ << "}\n";
    out_ << "inline std::string annotationValue(const std::string&,\n";
    out_ << "                                   const std::string&) {\n";
    out_ << "  return {};\n";
    out_ << "}\n";
    out_ << "}  // namespace coord_meta\n\n";
  }

  for (const auto& decl : module_.decls) {
    if (decl->kind != DeclKind::Enum || !decl->retainEnum) {
      continue;
    }
    out_ << "namespace coord_meta {\n";
    out_ << "struct EnumVariantRecord {\n";
    out_ << "  const char* name;\n";
    out_ << "  std::int64_t value;\n";
    out_ << "  std::int64_t ordinal;\n";
    out_ << "};\n";
    out_ << "inline constexpr EnumVariantRecord k" << decl->name
         << "Variants[] = {\n";
    for (std::size_t i = 0; i < decl->variants.size(); ++i) {
      out_ << "  {\"" << decl->variants[i].name << "\", "
           << decl->variants[i].resolvedValue << ", " << i << "},\n";
    }
    out_ << "};\n";
    out_ << "}  // namespace coord_meta\n\n";
  }
}

void CppEmitter::emitTestRunner() {
  out_ << "int coord_test_main() {\n";
  depth_ = 1;
  bool any = false;
  for (const auto& decl : module_.decls) {
    if (decl->kind != DeclKind::Function || !decl->isTest) {
      continue;
    }
    if (!testFilter_.empty() &&
        decl->name.find(testFilter_) == std::string::npos) {
      continue;
    }
    any = true;
    line("std::cout << \"[test] " + decl->name + "\\n\";");
    line(sanitize(decl->name) + "();");
  }
  if (!any) {
    line("std::cout << \"no tests\\n\";");
  }
  line("return 0;");
  depth_ = 0;
  out_ << "}\n";
}

void CppEmitter::emit() {
  descriptors_ = descriptor::Builder::build(module_);
  nativeDecls_ = native::nativeDeclarations(module_);
  emitPrelude();

  for (const auto& decl : module_.decls) {
    switch (decl->kind) {
      case DeclKind::Class:
        emitClass(*decl);
        break;
      case DeclKind::Enum:
        emitEnum(*decl);
        break;
      case DeclKind::Interface: {
        // Structurally callable interfaces (exactly one abstract operator())
        // are lowered to function value types at every use site, so they have
        // no C++ interface of their own.
        const bool callable = decl->resolvedType != nullptr &&
                              decl->resolvedType->functional;
        if (!callable) {
          emitInterface(*decl);
        }
        break;
      }
      case DeclKind::Function:
        if (decl->name != "main") {
          emitFunction(*decl);
        }
        break;
      case DeclKind::Const:
        emitConst(*decl);
        break;
      case DeclKind::Annotation:
        if (decl->isCore || decl->isStandard) {
          break;
        }
        emitAnnotationTraps(*decl);
        out_ << "// annotation '" << decl->name
             << "' is compile-time only except its proxy trap hooks.\n\n";
        break;
      default:
        break;
    }
  }

  if (testMode_) {
    emitTestRunner();
  } else {
    emitMainWrapper();
  }
  emitRetentionTables();
  emitRuntimeReflectionTables();
  out_ << "}  // namespace coord_program\n\n";

  if (testMode_) {
    out_ << "int main() {\n";
    out_ << "  coord_rt::enableUtf8Console();\n";
    out_ << "  const int __exit = coord_program::coord_test_main();\n";
    out_ << "  coord_rt::reportShareLeaks();\n";
    out_ << "  return __exit;\n";
    out_ << "}\n";
    return;
  }

  const Decl* mainDecl = nullptr;
  for (const auto& decl : module_.decls) {
    if (decl->kind == DeclKind::Function && decl->name == "main") {
      mainDecl = decl.get();
      break;
    }
  }
  const bool mainHasArgs =
      mainDecl != nullptr && !mainDecl->params.empty();
  const bool mainArgcForm =
      mainDecl != nullptr && mainDecl->params.size() == 2;
  out_ << "namespace {\n";
  out_ << "int coord_entry(const std::deque<std::string>& __coord_args) {\n";
  const auto emitMainCall = [&]() {
    out_ << "coord_program::coord_main(";
    if (mainHasArgs) {
      if (mainArgcForm) {
        out_ << "static_cast<int>(__coord_args.size()), ";
      }
      out_ << "__coord_args";
    }
    out_ << ')';
  };
  if (mainDecl != nullptr && mainDecl->isResult) {
    out_ << "  auto __main_result = ";
    emitMainCall();
    out_ << ";\n";
    out_ << "  if (!__main_result.ok) {\n";
    out_ << "    std::cerr << __main_result.error << '\\n';\n";
    out_ << "    return 1;\n";
    out_ << "  }\n";
    out_ << "  const int __exit = static_cast<int>(__main_result.value);\n";
    out_ << "  coord_rt::reportShareLeaks();\n";
    out_ << "  return __exit;\n";
  } else {
    out_ << "  const int __exit = static_cast<int>(";
    emitMainCall();
    out_ << ");\n";
    out_ << "  coord_rt::reportShareLeaks();\n";
    out_ << "  return __exit;\n";
  }
  out_ << "}\n";
  out_ << "}  // namespace\n\n";
  out_ << "// Windows/MSVC uses wmain so argv is always UTF-8 in the program.\n";
  out_ << "#if defined(_WIN32) && defined(_MSC_VER)\n";
  out_ << "int wmain(int argc, wchar_t** argv) {\n";
  out_ << "  coord_rt::enableUtf8Console();\n";
  out_ << "  std::deque<std::string> __coord_args;\n";
  out_ << "  for (int i = 0; i < argc; ++i) {\n";
  out_ << "    __coord_args.emplace_back(coord_rt::wideToUtf8(argv[i]));\n";
  out_ << "  }\n";
  out_ << "  return coord_entry(__coord_args);\n";
  out_ << "}\n";
  out_ << "#else\n";
  out_ << "int main(int argc, char** argv) {\n";
  out_ << "  coord_rt::enableUtf8Console();\n";
  out_ << "  std::deque<std::string> __coord_args;\n";
  out_ << "  for (int i = 0; i < argc; ++i) {\n";
  out_ << "    __coord_args.emplace_back(argv[i]);\n";
  out_ << "  }\n";
  out_ << "  return coord_entry(__coord_args);\n";
  out_ << "}\n";
  out_ << "#endif\n";
}

}  // namespace coord
