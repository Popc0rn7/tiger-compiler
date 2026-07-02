#ifndef TIGER_ENV_ENV_H_
#define TIGER_ENV_ENV_H_

#include "tiger/semant/types.h"
#include "tiger/symbol/symbol.h"

// Forward Declarations
namespace tr {
class Access;
class Level;
} // namespace tr

namespace llvm {
class FunctionType;
class Function;
} // namespace llvm

namespace env {
class EnvEntry {
public:
  bool readonly_;

  explicit EnvEntry(bool readonly = true) : readonly_(readonly) {}
  virtual ~EnvEntry() = default;
};

class VarEntry : public EnvEntry {
public:
  tr::Access *access_;
  type::Ty *ty_;

  // For lab4(semantic analysis) only
  explicit VarEntry(type::Ty *ty, bool readonly = false)
      : EnvEntry(readonly), ty_(ty), access_(nullptr){};

  // For lab5(translate IR tree)
  VarEntry(tr::Access *access, type::Ty *ty, bool readonly = false)
      : EnvEntry(readonly), ty_(ty), access_(access){};
};

class FunEntry : public EnvEntry {
public:
  tr::Level *level_;
  type::TyList *formals_;
  type::Ty *result_;

  llvm::FunctionType *func_type_;
  llvm::Function *func_;

  // For lab4(semantic analysis) only
  FunEntry(type::TyList *formals, type::Ty *result)
      : formals_(formals), result_(result), level_(nullptr),
        func_type_(nullptr), func_(nullptr) {}

  FunEntry(tr::Level *level, type::TyList *formals, type::Ty *result,
           std::string str);

  // For lab5(translate IR tree)
  FunEntry(tr::Level *level, type::TyList *formals, type::Ty *result,
           llvm::FunctionType *func_type, llvm::Function *func)
      : formals_(formals), result_(result), level_(level),
        func_type_(func_type), func_(func) {}
};

using VEnv = sym::Table<env::EnvEntry>;
using TEnv = sym::Table<type::Ty>;
using VEnvPtr = sym::Table<env::EnvEntry> *;
using TEnvPtr = sym::Table<type::Ty> *;
} // namespace env

#endif // TIGER_ENV_ENV_H_
