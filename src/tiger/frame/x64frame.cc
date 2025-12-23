#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Type.h>
#include <llvm/IR/Value.h>

#include "tiger/frame/x64frame.h"
#include "tiger/translate/translate.h"

extern frame::RegManager *reg_manager;
extern llvm::IRBuilder<> *ir_builder;
extern llvm::Module *ir_module;

namespace frame {

X64RegManager::X64RegManager() : RegManager() {
  for (int i = 0; i < REG_COUNT; i++)
    regs_.push_back(temp::TempFactory::NewTemp());

  std::array<std::string_view, REG_COUNT> reg_name{
      "%rax", "%rbx", "%rcx", "%rdx", "%rsi", "%rdi", "%rbp", "%rsp",
      "%r8",  "%r9",  "%r10", "%r11", "%r12", "%r13", "%r14", "%r15"};
  int reg = RAX;
  for (auto &name : reg_name) {
    temp_map_->Enter(regs_[reg], new std::string(name));
    reg++;
  }
}

temp::TempList *X64RegManager::Registers() {
  const std::array reg_array{
      RAX, RBX, RCX, RDX, RSI, RDI, RBP, R8, R9, R10, R11, R12, R13, R14, R15,
  };
  auto *temp_list = new temp::TempList();
  for (auto &reg : reg_array)
    temp_list->Append(regs_[reg]);
  return temp_list;
}

temp::TempList *X64RegManager::ArgRegs() {
  const std::array reg_array{RDI, RSI, RDX, RCX, R8, R9};
  auto *temp_list = new temp::TempList();
  ;
  for (auto &reg : reg_array)
    temp_list->Append(regs_[reg]);
  return temp_list;
}

temp::TempList *X64RegManager::CallerSaves() {
  std::array reg_array{RAX, RDI, RSI, RDX, RCX, R8, R9, R10, R11};
  auto *temp_list = new temp::TempList();
  ;
  for (auto &reg : reg_array)
    temp_list->Append(regs_[reg]);
  return temp_list;
}

temp::TempList *X64RegManager::CalleeSaves() {
  std::array reg_array{RBP, RBX, R12, R13, R14, R15};
  auto *temp_list = new temp::TempList();
  ;
  for (auto &reg : reg_array)
    temp_list->Append(regs_[reg]);
  return temp_list;
}

temp::TempList *X64RegManager::ReturnSink() {
  temp::TempList *temp_list = CalleeSaves();
  temp_list->Append(regs_[SP]);
  temp_list->Append(regs_[RV]);
  return temp_list;
}

int X64RegManager::WordSize() { return 8; }

temp::Temp *X64RegManager::FramePointer() { return regs_[FP]; }

// This access is specific for x64 architecture.
class InFrameAccess : public Access {
public:
  int offset;
  frame::Frame *parent_frame;

  explicit InFrameAccess(int offset, frame::Frame *parent): offset(offset), parent_frame(parent) {}

  // Get the address of the in-frame variable. Always return the address so we
  // can store/load from it.
  llvm::Value *ToLLVMVal(llvm::Value *frame_addr_ptr) const override {
    // 1. 将 frame_addr_ptr (i64) 转换为指针类型
    llvm::Type *ptr_type = ir_builder->getPtrTy();
    llvm::Value *base_ptr = ir_builder->CreateIntToPtr(
        frame_addr_ptr, ptr_type);
    
    // 2. 创建偏移量常量
    llvm::Value *offset_val = llvm::ConstantInt::get(
        ir_builder->getInt64Ty(), offset);
    
    // 3. 使用 GEP 计算变量地址: base_ptr + offset
    llvm::Value *var_addr = ir_builder->CreateGEP(
        ir_builder->getInt8Ty(),  // 以字节为单位
        base_ptr,
        offset_val);
    
    // 4. 返回变量地址（指针）
    return var_addr;
  }
};

class [[deprecated]] InRegAccess : public Access {
public:
  temp::Temp *reg;

  explicit InRegAccess(temp::Temp *reg) : reg(reg) {}

  llvm::Value *ToLLVMVal(llvm::Value *frame_addr_ptr) const override {
    // assert(0);
    return nullptr;
  }
};

class X64Frame : public Frame {
public:
  X64Frame(temp::Label *name, std::list<frame::Access *> *formals)
      : Frame(8, 0, name, formals) {}

  [[nodiscard]] std::string GetLabel() const override { return name_->Name(); }
  [[nodiscard]] temp::Label *Name() const override { return name_; }
  [[nodiscard]] std::list<frame::Access *> *Formals() const override {
    return formals_;
  }
  frame::Access *AllocLocal(bool escape) override {
    frame::Access *access;

    access = new InFrameAccess(offset_, this);
    offset_ += reg_manager->WordSize();

    return access;
  }
};

frame::Frame *NewFrame(temp::Label *name, std::list<bool> formals) {
  /* TODO: Put your lab5 code here */
  
  // 先创建 formals Access 列表
  auto *formals_list = new std::list<frame::Access *>();
  
  // 创建 X64Frame（此时 formals_list 是空的，后续会填充）
  X64Frame *frame = new X64Frame(name, formals_list);
  
  // 为每个 formal 创建 Access
  int offset = 0;
  for (bool escape : formals) {
    (void)escape; // 当前 Access 实现统一放入 frame
    formals_list->push_back(new InFrameAccess(offset, frame));
    offset += reg_manager->WordSize();
  }
  // offset设定为栈顶偏移量
  frame->offset_ = offset;
  return frame;
}
} // namespace frame
