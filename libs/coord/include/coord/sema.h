#pragma once

#include "coord/ast.h"
#include "coord/modules/annotation_registry.h"

#include <cstddef>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace coord {

enum class TypeKind {
  Error,
  Void,
  Bool,
  Int,
  Fix,
  Float,
  Complex,
  Record,
  Char,
  String,
  Null,
  ErrorValue,
  Description,
  Class,
  Enum,
  Interface,
  Annotation,
  Function,
  Descriptor,
  Reflection,
  Reflector,
  Proxy,
  SharePtr,
  Pointer,
  Thread,
  ScopedThread,
  Mutex,
  TimedMutex,
  SharedMutex,
  ReentrantMutex,
  ScopedLock,
  Atomic,
  Array,
  Queue,
  ArrayView,
  Map,
  Set,
  Result,
  Expect,
};

struct Type;

struct FieldInfo {
  std::string name;
  Type* type = nullptr;
  const Decl* decl = nullptr;
  Access access = Access::Default;
  Type* owner = nullptr;
  /// True when the field declaration carries any explicit numeric annotation
  /// (@Length/@Radix/@Power); a fix field without one cannot receive a fix
  /// value of a different shape.
  bool hasFixAnnotations = false;
};

struct MethodInfo {
  std::string name;
  Type* returnType = nullptr;
  std::vector<Type*> paramTypes;
  const Decl* decl = nullptr;
  bool isVirtual = false;
  bool isFinal = false;
  Access access = Access::Default;
  Type* owner = nullptr;
};

struct EnumVariantInfo {
  std::string name;
  std::int64_t value = 0;
};

struct AnnotationInfo {
  std::string name;
  bool isMeta = false;
  bool repeatable = false;
  bool inherit = false;
  bool documented = false;
  bool targetAll = true;
  bool retentionRuntime = false;
  bool retentionInvocation = false;
  bool isIntrinsic = false;
  std::string processorMethod;
  std::set<std::string> targets;
  const Decl* decl = nullptr;
};

struct Type {
  TypeKind kind = TypeKind::Error;
  std::string name;
  Type* base = nullptr;
  Type* pointee = nullptr;
  std::int64_t arrayLength = 0;
  /// Static numeric metadata. `length` is the raw integer width (0 = default),
  /// `radix` the raw scaling base (0 = 10) and `power` the fixed-point power
  /// (raw = semantic * radix^power). Only TypeKind::Fix carries radix/power.
  int length = 0;
  int radix = 0;
  int power = 0;
  const Decl* decl = nullptr;
  Type* returnType = nullptr;
  bool builtin = false;
  bool unordered = false;
  bool isUnion = false;
  /// Container element metadata: true when the element/value type argument
  /// carried an explicit @Length/@Radix/@Power annotation. It makes the
  /// element a conversion target (like an annotated declaration) for literals
  /// and push/set operations. `key...` is the key side of a map.
  bool elementShapeExplicit = false;
  bool elementPowerExplicit = false;
  bool keyShapeExplicit = false;
  bool keyPowerExplicit = false;
  /// Set for structurally callable interfaces: exactly one abstract method,
  /// which must be `operator()`. Such a type is lowered to a function value
  /// target; default methods may accompany the abstract `operator()`.
  bool functional = false;
  std::string functionalMethod;
  std::vector<FieldInfo> fields;
  std::vector<MethodInfo> methods;
  std::vector<Type*> interfaces;
  std::vector<Type*> alternatives;
  std::vector<EnumVariantInfo> variants;

  [[nodiscard]] bool isMeta() const;
  [[nodiscard]] bool isInteger() const {
    return kind == TypeKind::Int;
  }
  [[nodiscard]] bool isNumeric() const {
    return kind == TypeKind::Int || kind == TypeKind::Fix ||
           kind == TypeKind::Float;
  }
  /// `complex` is a non-generic builtin value type: `pointee` is its component
  /// type (default `float`, or `fix` when the declaration carries @Power).
  [[nodiscard]] bool isComplex() const { return kind == TypeKind::Complex; }
};

/// A pointer to a function type is the explicit function-pointer type
/// `((A) -> R)*`; it is represented by a raw C++ function pointer and can only
/// hold a capture-free function value.
[[nodiscard]] inline bool isFunctionPointerType(const Type* type) {
  return type != nullptr && type->kind == TypeKind::Pointer &&
         type->pointee != nullptr && type->pointee->kind == TypeKind::Function;
}

/// The callable signature carried by a function type or a function-pointer
/// type; null for every other type.
[[nodiscard]] inline Type* functionSignatureOf(Type* type) {
  if (type == nullptr) {
    return nullptr;
  }
  if (type->kind == TypeKind::Function) {
    return type;
  }
  return isFunctionPointerType(type) ? type->pointee : nullptr;
}

/// True when a lambda may target `type` (a function value, a function pointer
/// or a structurally callable interface checked separately).
[[nodiscard]] inline bool isLambdaTargetType(const Type* type) {
  return type != nullptr &&
         (type->kind == TypeKind::Function ||
          type->kind == TypeKind::Interface || type->kind == TypeKind::Error ||
          isFunctionPointerType(type));
}

/// Properties of an enclosing variable at the point a lambda references it.
struct LambdaCaptureRef {
  int scopeDepth = 0;
  int borrowDepth = 0;
};

/// Capture bookkeeping for the lambda body currently being checked.
struct LambdaContext {
  bool explicitList = false;
  bool hasDefault = false;
  bool defaultByRef = false;
  bool capturesThis = false;
  bool usesThis = false;
  std::size_t scopeBoundary = 0;
  /// Explicitly named captures: name -> true when captured by reference.
  std::unordered_map<std::string, bool> namedCaptures;
  /// Effective capture mode of every name the lambda captures.
  std::unordered_map<std::string, bool> captured;
  /// Declaration properties of explicitly named captures.
  std::unordered_map<std::string, LambdaCaptureRef> namedRefs;
  /// Every enclosing name referenced from the body.
  std::unordered_map<std::string, LambdaCaptureRef> refs;
};

class Checker {
public:
  Checker(SourceManager& sources, DiagnosticEngine& diagnostics);

  bool check(ModuleAst& module);

  std::map<std::string, std::vector<std::string>> importAliases_;

  [[nodiscard]] Type* lookupType(std::string_view name) const;
  [[nodiscard]] Type* errorType() const { return errorType_; }
  [[nodiscard]] Type* intType() const { return intType_; }
  [[nodiscard]] Type* stringType() const { return stringType_; }
  [[nodiscard]] Type* boolType() const { return boolType_; }
  [[nodiscard]] const std::vector<std::unique_ptr<Type>>& types() const {
    return types_;
  }
  [[nodiscard]] const std::vector<const Decl*>& orderedDecls() const {
    return orderedDecls_;
  }

private:
  struct Variable {
    Type* type = nullptr;
    bool isConst = false;
    bool isOptional = false;
    bool isUnique = false;
    bool isShare = false;
    bool isWeak = false;
    bool moved = false;
    bool narrowed = false;
    /// True when the declaration site carried any explicit numeric annotation;
    /// needed to allow fix-to-fix conversions through the target type.
    bool hasFixAnnotations = false;
    ProxyPolicy proxyPolicy = ProxyPolicy::Error;
    const Expr* optionalDefault = nullptr;
    const Decl* field = nullptr;
    /// Lexical scope depth of the declaration; deeper scopes end earlier.
    int scopeDepth = 0;
    /// Borrow lifetime carried by a function-typed value (see LambdaInfo):
    /// 0 owns everything, -1 is a call-scoped borrow, positive is the scope
    /// depth of the borrowed local.
    int borrowDepth = 0;
  };

  /// A lexical scope corresponds to one `{ ... }` block. Class bodies and the
  /// module top level are scopes too; they contain declarations rather than
  /// local variables, but they participate in the same lookup chain.
  struct Scope {
    enum class Kind { Module, Class, Function, Block };
    Kind kind = Kind::Block;
    std::unordered_map<std::string, Variable> variables;
  };

  void initializeBuiltins();
  Type* makeType(TypeKind kind, std::string name, Type* base);
  /// Canonical static-scale fix type for (raw width, radix, power); the
  /// default `fix` type is (64, 10, 0).
  Type* makeFixType(int length, int radix, int power);
  /// Canonical non-generic `complex` type for a component type: `float`
  /// (the default) or a canonical `fix` shape.
  Type* makeComplexType(Type* component);
  /// Encodes a decimal imaginary literal (`7i`, `7.5i`) into the target complex
  /// component type and returns true when it was coerced.
  bool coerceImaginaryLiteral(Expr* expr, Type* target, bool targetPowerExplicit,
                              Span span);
  /// Applies the target complex shape to a bare imaginary literal, mirroring
  /// applyFixTargetContext for `fix`.
  void applyComplexTargetContext(Expr* value, Type* target,
                                 bool targetExplicit, Span span);
  /// Applies @Length/@Radix/@Power metadata from a type expression to its
  /// resolved base type, performing integer/float -> fix promotion.
  Type* resolveNumericType(TypeExpr* type, Type* base);
  /// Encodes a fractional literal into the target fix type's raw integer and
  /// returns true when the expression was coerced. Reports E2103 when the
  /// target has no explicit @Power and E2105 when the literal cannot be
  /// represented.
  bool coerceFractionLiteral(Expr* expr, Type* target, bool targetPowerExplicit,
                             Span span);
  [[nodiscard]] static bool isFractionLiteral(const Expr* expr);
  [[nodiscard]] static bool hasFractionLiteralOperand(const Expr* expr);
  /// Looks up whether a variable/field/parameter target carried explicit
  /// numeric annotations.
  [[nodiscard]] bool targetHasFixAnnotations(const Expr* target);
  void checkIntegerLiteralTarget(const Expr* value, Type* target, Span span);
  /// Rejects an implicit fix-to-fix conversion unless the target type carried
  /// an explicit @Length/@Radix/@Power annotation.
  void checkFixTargetConversion(Type* from, Type* to, bool targetExplicit,
                                Span span, const std::string& context);
  /// Applies a declaration/return/argument target to a fix expression. For a
  /// division the explicit target overrides the natural power.
  void applyFixTargetContext(Expr* value, Type* target, bool targetExplicit,
                             Span span);
  [[nodiscard]] static int nextFixLength(int bits);
  [[nodiscard]] static int fixAddLength(int left, int right);
  [[nodiscard]] static int fixMulLength(int left, int right);
  [[nodiscard]] static bool fixPowerScaleFits(int radix, int power);
  Type* makePointerType(Type* pointee);
  Type* makeSharePtrType(Type* pointee);
  Type* makeArrayType(Type* element, std::int64_t length,
                      bool elementShapeExplicit = false,
                      bool elementPowerExplicit = false);
  Type* makeQueueType(Type* element, bool elementShapeExplicit = false,
                      bool elementPowerExplicit = false);
  Type* makeArrayViewType(Type* element, bool elementShapeExplicit = false,
                          bool elementPowerExplicit = false);
  Type* makeMapType(Type* key, Type* value, bool unordered,
                    bool keyShapeExplicit = false,
                    bool keyPowerExplicit = false,
                    bool valueShapeExplicit = false,
                    bool valuePowerExplicit = false);
  Type* makeSetType(Type* element, bool unordered,
                    bool elementShapeExplicit = false,
                    bool elementPowerExplicit = false);
  Type* makeResultType(Type* success, bool expect);
  Type* makeUnionType(std::vector<Type*> alternatives);
  Type* makeIntersectType(std::vector<Type*> parts);

  void declareTopLevel(ModuleAst& module);
  void registerAnnotations(ModuleAst& module);
  void validateAnnotations(const std::vector<AnnotationUse>& annotations,
                           std::string_view target, Span span,
                           bool allowTypeTarget = false);
  void validateDoc(Decl& decl);
  Type* makeFunctionType(std::vector<Type*> params, Type* returnType);
  void checkLambda(Expr* expr, Type* expected);
  /// Checks a lambda against a concrete target type. Generic lambdas are
  /// monomorphized first by specializeGenericLambda.
  void checkLambdaAgainst(Expr* expr, Type* expected);
  /// Monomorphizes a generic lambda from a concrete function target
  /// (`expected`) or from the argument types of a direct call (`argTypes`).
  /// Binds the inferred type arguments in a type scope, verifies every bound
  /// (`<T extends Bound>`), checks the body for that specialization and returns
  /// the concrete function type; returns nullptr after reporting E2123/E2124
  /// when inference or the constraint fails. `expr->resolvedType` is left at
  /// the concrete function type (or the declared target).
  Type* specializeGenericLambda(Expr* expr, Type* expected,
                                const std::vector<Type*>* argTypes, Span span);
  /// Validates `[captures]`, records how outer names are captured, and computes
  /// the closure's borrow lifetime. Mirrors checkLambda's lexical boundary.
  void resolveLambdaCaptures(Expr* expr);
  /// Infers the type parameters of a generic top-level function from the call
  /// arguments. Non-lambda arguments are checked once and recorded in
  /// `argumentTypes`; a lambda argument contributes its declared signature at
  /// this stage and its body is checked later against the inferred parameter.
  /// Binds the inferred types in the current type scope and records them on the
  /// call. Returns false after reporting E2123/E2124 when inference fails.
  bool inferGenericFunctionArguments(const Decl& function, Expr& call,
                                     std::vector<Type*>& argumentTypes,
                                     std::vector<bool>& argumentChecked);
  /// Unifies one declared parameter type expression with a concrete argument
  /// type, binding the generic type parameters it mentions.
  void unifyGenericType(const TypeExpr* declared, Type* concrete,
                        std::unordered_map<std::string, Type*>& inferred,
                        bool& conflicting, Span at);
  /// Records a reference to an enclosing variable from the current lambda body
  /// and rejects unlisted names when the capture list is explicit.
  void recordCaptureUse(const Expr* expr, const std::string& name,
                        const Variable& variable, std::size_t scopeIndex);
  /// Rejects implicit `this` access when an explicit capture list lacks [this].
  void recordThisCapture(Span span);
  /// Rejects assignment/++/-- through an explicit by-value capture (E2088).
  void checkCaptureMutation(const Expr* target, Span span);
  /// Computes the borrow lifetime of one lambda from its resolved captures.
  [[nodiscard]] int evaluateLambdaBorrow(const LambdaContext& context) const;
  /// Reports E2039 when a closure value would outlive its borrow.
  void checkClosureEscape(const Expr* value, std::string_view where);
  void checkShareTypeCycles(ModuleAst& module);
  int resolveLength(const std::vector<AnnotationUse>& annotations, Type* type,
                    Span span);
  void inheritAnnotations(Decl& target, const Decl* source);
  [[nodiscard]] static bool isMetaAnnotationName(std::string_view name);
  [[nodiscard]] static bool isBuiltinAnnotationName(std::string_view name);
  void checkClass(Decl& decl);
  /// Reads `@Copy(Deep|Shallow)` and validates the class's copy strategy
  /// against its field types.
  void validateCopyClass(Decl& decl);
  [[nodiscard]] bool classRequiresExplicitCopy(const Type* type) const;
  [[nodiscard]] bool classHasOwningFields(const Type* type) const;
  [[nodiscard]] bool isDeepCopyable(const Type* type,
                                    std::set<const Type*>& visiting);
  [[nodiscard]] bool needsExplicitCopy(const Type* type,
                                       std::set<const Type*>& visiting) const;
  std::unordered_map<const Type*, bool> deepCopyCache_;  void checkEnum(Decl& decl);
  void checkInterface(Decl& decl);
  void checkAnnotation(Decl& decl);
  void checkFunction(Decl& decl);
  void checkConst(Decl& decl);
  void checkMethod(Decl& decl, Type* owner, bool allowMeta = false);
  void checkConstructorDecl(Decl& decl);
  void checkDestructorBody(Decl& classDecl, Decl& destructor);
  void synthesizeDestructor(Decl& classDecl);
  void validateProxyHandler(Decl& decl);
  void validateInvocationHandler(Decl& decl);

  Type* resolveType(TypeExpr* type, bool allowMeta);
  Type* resolveNamedType(TypeExpr* type, bool allowMeta);
  /// Lowers a structurally callable interface type reference (exactly one
  /// abstract `operator()`) to its equivalent function type by substituting the
  /// interface's generic arguments into the operator's signature.
  Type* instantiateCallableInterface(Type* iface, TypeExpr* type,
                                     bool allowMeta);

  void pushScope(Scope::Kind kind);
  void popScope();
  void pushTypeScope();
  void popTypeScope();
  void bindGenericParams(const std::vector<GenericParam>& generics,
                         bool allowMeta);
  void declareVariable(const std::string& name, Type* type, bool isConst,
                       const Decl* field, Span span,
                       bool isOptional = false,
                       ProxyPolicy proxyPolicy = ProxyPolicy::Error,
                       const Expr* optionalDefault = nullptr);

  /// Applies the @Optional policy when a value is used without narrowing.
  /// Returns true when the access is allowed (narrowed or non-Error policy).
  bool checkOptionalDirectAccess(Expr* expr, std::string_view action);
  void applyOptionalNarrowing(
      const Expr* condition, bool truth,
      std::vector<std::pair<std::string, bool>>& undo);
  void restoreOptionalNarrowing(
      std::vector<std::pair<std::string, bool>>& undo);

  [[nodiscard]] Variable* lookupVariable(std::string_view name,
                                         std::size_t* scopeIndex = nullptr);
  [[nodiscard]] const Decl* lookupFunction(std::string_view name,
                                           std::size_t argc) const;
  [[nodiscard]] const FieldInfo* lookupField(Type* type,
                                             std::string_view name) const;
  [[nodiscard]] const MethodInfo* lookupMethod(Type* type,
                                               std::string_view name,
                                               std::size_t argc) const;

  Type* checkExpr(Expr* expr);
  Type* checkIfExpr(Expr* expr);
  Type* checkMethodRef(Expr* expr);
  [[nodiscard]] const MethodInfo* findMethodByName(Type* type,
                                                   const std::string& name,
                                                   int& count) const;
  Type* checkCall(Expr* expr);
  /// Recognizes the built-in methods of the scalar numeric types
  /// (`absolute`, `magnitude`, `negative`, `powerAsBase`,
  /// `powerAsExponential`, `logarithmAsBase`, `logarithmAsExponential`).
  /// These are language intrinsics: they never enter the ordinary class method
  /// overload set. Returns true when the call was checked here.
  bool checkNumericMethodCall(Expr* expr, Expr* callee, Type* baseType);
  /// Recognizes the `@Proxy` member queries (`has`, `keys`, `describe`,
  /// `deleteProperty`) on a proxy target. Returns nullptr when the call is not
  /// a proxy query (including when a real method/function field wins), the
  /// query result type otherwise.
  Type* checkProxyQuery(Expr* expr, Expr* callee, Type* baseType);
  Type* checkMember(Expr* expr);
  Type* checkUnary(Expr* expr);
  Type* checkBinary(Expr* expr);
  Type* checkAssign(Expr* expr);

  void checkStmt(Stmt* stmt);
  void checkBlock(Stmt* block);
  void checkDestroy(Stmt* stmt);

  /// @Lock write-set bookkeeping for the block currently being checked.
  struct LockCaptureInfo {
    Stmt::LockCaptureKind kind = Stmt::LockCaptureKind::Value;
    std::size_t scopeDepth = 0;
  };
  struct LockBlockContext {
    std::size_t blockDepth = 0;
    Stmt::LockMode mode = Stmt::LockMode::Exclusive;
    std::unordered_map<std::string, LockCaptureInfo> captures;
  };
  std::vector<LockBlockContext> lockBlocks_;
  void validateLockBlock(Stmt* stmt);
  void checkLockWrite(Expr* target, Span span);
  void checkLockCall(const Expr* base, const MethodInfo* method, Span span);
  [[nodiscard]] bool lockCaptureRoot(const Expr* expr, std::string& name,
                                     bool& isThis) const;
  [[nodiscard]] const LockCaptureInfo* findLockCapture(
      const std::string& name) const;
  /// Innermost active lock block that governs a variable: the innermost block
  /// that declares a capture for it, or the innermost block whose body contains
  /// it when no active block captures it. Returns null when no active block
  /// governs the variable. Nested Reentrant blocks rely on this fallback so an
  /// outer capture remains usable without repeating it in every inner block.
  [[nodiscard]] const LockBlockContext* findGoverningLock(
      const std::string& name, std::size_t scopeIndex) const;

  /// @Transaction blocks currently being checked; nesting is rejected but the
  /// stack is still maintained so the block body is checked normally.
  std::vector<const Stmt*> transactionBlocks_;
  void validateTransactionBlock(Stmt* stmt);
  [[nodiscard]] static bool implementsTransactionProtocol(const Type* type);
  [[nodiscard]] static bool isTransactionBlock(const Stmt* stmt);

  /// Exhaustiveness bookkeeping for one match statement.
  struct MatchCoverage {
    std::set<std::string> variants;
    bool exhaustive = false;
  };
  void checkMatchPattern(Pattern* pattern, Type* value,
                         MatchCoverage& coverage, bool guarded, Span span);

  [[nodiscard]] bool isSubtype(Type* from, Type* to) const;
  [[nodiscard]] bool assignable(Type* from, Type* to) const;
  [[nodiscard]] bool convertible(Type* from, Type* to);
  [[nodiscard]] bool canAccess(Access access, Type* owner) const;
  void requireAssignable(Type* from, Type* to, Span span,
                         const std::string& context);
  /// Like requireAssignable, but also accepts a capture-free function value
  /// (a `[]`, omitted or default-capture lambda with no effective captures, a
  /// static method reference or an unbound instance method reference) when the
  /// target is a function-pointer type. A capturing value reports E2079.
  void requireFunctionValueAssignable(Type* from, Type* to, const Expr* value,
                                      Span span, const std::string& context);
  /// True when `value` is a function-value literal that holds no state and may
  /// therefore decay to a raw function pointer.
  [[nodiscard]] bool isCaptureFreeFunctionValue(const Expr* value) const;

  [[nodiscard]] bool isUserClass(Type* type) const {
    return type != nullptr && type->kind == TypeKind::Class &&
           type->decl != nullptr;
  }

  SourceManager& sources_;
  DiagnosticEngine& diagnostics_;

  std::vector<std::unique_ptr<Type>> types_;
  std::unordered_map<std::string, Type*> typeMap_;
  std::unordered_map<std::string, Type*> pointerTypes_;
  std::unordered_map<std::string, Type*> compositeTypes_;

  Type* errorType_ = nullptr;
  Type* voidType_ = nullptr;
  Type* classType_ = nullptr;
  Type* enumerationType_ = nullptr;
  Type* intType_ = nullptr;
  Type* fixType_ = nullptr;
  Type* floatType_ = nullptr;
  Type* complexType_ = nullptr;
  Type* recordType_ = nullptr;
  Type* charType_ = nullptr;
  Type* boolType_ = nullptr;
  Type* stringType_ = nullptr;
  Type* nullType_ = nullptr;
  Type* errorValueType_ = nullptr;
  Type* descriptionType_ = nullptr;
  Type* annotationType_ = nullptr;
  Type* functionType_ = nullptr;
  Type* descriptorType_ = nullptr;
  Type* reflectionType_ = nullptr;
  Type* reflectorType_ = nullptr;
  Type* proxyType_ = nullptr;
  Type* threadType_ = nullptr;
  Type* scopedThreadType_ = nullptr;
  Type* mutexType_ = nullptr;
  Type* timedMutexType_ = nullptr;
  Type* sharedMutexType_ = nullptr;
  Type* reentrantMutexType_ = nullptr;
  Type* scopedLockType_ = nullptr;
  Type* atomicType_ = nullptr;

  std::unordered_map<std::string, Decl*> typeDecls_;
  std::unordered_map<std::string, std::vector<Decl*>> functions_;
  std::unordered_map<std::string, Decl*> consts_;
  std::unordered_map<std::string, AnnotationInfo> annotations_;
  annotation::Registry annotationRegistry_;
  std::vector<const Decl*> orderedDecls_;

  std::vector<Scope> scopes_;
  std::vector<std::unordered_map<std::string, Type*>> typeScopes_;
  std::vector<LambdaContext> lambdaContexts_;

  Type* currentClass_ = nullptr;
  Decl* currentClassDecl_ = nullptr;
  Decl* currentFunction_ = nullptr;
  Type* currentReturnType_ = nullptr;
  /// Explicit fix target for the expression currently being checked (only set
  /// around a direct declaration/assignment/return/argument initializer). It
  /// lets `*` and `/` compute at the target scale so 64x64 products can use a
  /// wide intermediate instead of the (possibly unscalable) natural power.
  Type* expectedFixTarget_ = nullptr;
  /// Explicit complex target for a bare imaginary literal in the current
  /// declaration/assignment/return initializer.
  Type* expectedComplexTarget_ = nullptr;
  bool inDestructor_ = false;
  int loopDepth_ = 0;
  bool moduleUnsafe_ = false;
  bool classUnsafe_ = false;
  bool unsafeScope_ = false;

  std::vector<std::string> destroyedFields_;
};

}  // namespace coord
