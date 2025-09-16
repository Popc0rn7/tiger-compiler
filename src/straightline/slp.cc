#include <iostream>

#include "slp.h"

namespace absyn {
int absyn::CompoundStm::MaxArgs() const {
  // TODO: put your code here (lab1).
  return stm1->MaxArgs() + stm2->MaxArgs();
}

Table *absyn::CompoundStm::Interp(Table *t) const {
  // TODO: put your code here (lab1).
  return nullptr;
}

int absyn::AssignStm::MaxArgs() const {
  // TODO: put your code here (lab1).
  return exp->MaxArgs();
}

Table *absyn::AssignStm::Interp(Table *t) const {
  // TODO: put your code here (lab1).
  return nullptr;
}

int absyn::PrintStm::MaxArgs() const {
  // TODO: put your code here (lab1).
  return 1 + exps->MaxArgs();
}

Table *absyn::PrintStm::Interp(Table *t) const {
  // TODO: put your code here (lab1).
  return nullptr;
}

int absyn::IdExp::MaxArgs() const {
  return 0;
}

int absyn::NumExp::MaxArgs() const {
  return 0;
}

int absyn::OpExp::MaxArgs() const {
  return left_->MaxArgs() + right_->MaxArgs();
}

int absyn::EseqExp::MaxArgs() const {
  return stm->MaxArgs() + exp->MaxArgs();
}

int absyn::ExpList::MaxArgs() const {
  int max_args = 0;
  for (const auto &exp : exp_list_) {
    max_args += exp->MaxArgs();
  }
  return max_args;
}

int absyn::ExpList::NumExps() const {
  return exp_list_.size();
}

int Table::Lookup(const std::string &key) const {
  // TODO: put your code here (lab1).
  if (key == id) return value;
  if (tail != nullptr) return -1;
  return tail->Lookup(key);
  return 0;
}

Table *Table::Update(const std::string &key, int val) const {
  // TODO: put your code here (lab1).
  Table *new_table = new Table(key, val, this);
  return new_table;
}
} // namespace absyn
