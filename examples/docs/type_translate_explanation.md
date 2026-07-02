# Tiger 类型 Translate 实现说明

本文档说明 `NameTy`, `RecordTy`, `ArrayTy` 的 Translate 实现以及使用示例。

## 实现说明

### 1. NameTy::Translate

`NameTy` 表示类型别名，例如 `type int_alias = int`。

**实现逻辑：**
- 在类型环境 `tenv` 中查找类型名称
- 如果未找到，报告错误并返回 `IntTy` 作为默认类型
- 如果找到，直接返回该类型

**示例代码：**
```tiger
type int_alias = int
type string_alias = string
```

**AST 表示：**
- `NameTy(loc, sym::Symbol("int_alias"))` → 查找 `tenv` 中的 `int_alias`，返回对应的 `type::Ty*`

### 2. RecordTy::Translate

`RecordTy` 表示记录类型（结构体），例如 `type person = {name: string, age: int}`。

**实现逻辑：**
1. 创建新的 `type::FieldList`
2. 遍历抽象语法树中的每个字段：
   - 使用 `tenv->Look(field->typ_)` 查找字段类型（`field->typ_` 是类型名称的 Symbol）
   - 如果类型未定义，报告错误并使用 `IntTy` 作为默认类型
   - 创建 `type::Field` 并添加到 `type::FieldList` 中（使用 `ActualTy()` 获取实际类型）
3. 创建并返回 `type::RecordTy`

**示例代码：**
```tiger
type person = {
    name: string,
    age: int,
    id: int
}
```

**AST 表示：**
- `RecordTy(loc, FieldList(...))`
  - 字段：`Field(loc, sym::Symbol("name"), sym::Symbol("string"))`
  - 字段：`Field(loc, sym::Symbol("age"), sym::Symbol("int"))`
  - 字段：`Field(loc, sym::Symbol("id"), sym::Symbol("int"))`

**转换过程：**
1. 遍历字段列表
2. 对每个字段，查找 `tenv` 中的类型（如 `string`, `int`）
3. 创建 `type::Field(name, actual_type)` 并添加到 `type::FieldList`
4. 创建 `type::RecordTy(field_list)` 并返回

### 3. ArrayTy::Translate

`ArrayTy` 表示数组类型，例如 `type int_array = array of int`。

**实现逻辑：**
1. 使用 `tenv->Look(array_)` 查找数组元素类型（`array_` 是类型名称的 Symbol）
2. 如果类型未定义，报告错误并返回 `ArrayTy(IntTy)` 作为默认类型
3. 如果找到，使用 `ActualTy()` 获取实际类型，创建并返回 `type::ArrayTy`

**示例代码：**
```tiger
type int_array = array of int
type person_array = array of person
```

**AST 表示：**
- `ArrayTy(loc, sym::Symbol("int"))` → 查找 `tenv` 中的 `int`，返回 `type::ArrayTy(type::IntTy::Instance())`

## 完整示例

### 示例 1: 简单类型定义
```tiger
let
    type int_alias = int
    type string_alias = string
in
    0
end
```

**Translate 过程：**
1. `NameTy("int_alias")` → 查找 `tenv`，找到 `int`，返回 `type::IntTy::Instance()`
2. `NameTy("string_alias")` → 查找 `tenv`，找到 `string`，返回 `type::StringTy::Instance()`

### 示例 2: 记录类型
```tiger
let
    type person = {
        name: string,
        age: int
    }
in
    0
end
```

**Translate 过程：**
1. `RecordTy(FieldList(...))` → 
   - 字段1: 查找 `string` → `type::StringTy::Instance()`
   - 字段2: 查找 `int` → `type::IntTy::Instance()`
   - 创建 `type::FieldList` 包含两个 `type::Field`
   - 返回 `type::RecordTy(field_list)`

### 示例 3: 数组类型
```tiger
let
    type int_array = array of int
in
    0
end
```

**Translate 过程：**
1. `ArrayTy("int")` → 查找 `tenv` 中的 `int`，返回 `type::ArrayTy(type::IntTy::Instance())`

### 示例 4: 嵌套类型
```tiger
let
    type point = {
        x: int,
        y: int
    }
    type point_array = array of point
in
    0
end
```

**Translate 过程：**
1. `RecordTy(...)` → 创建 `type::RecordTy` 表示 `point`
2. `ArrayTy("point")` → 查找 `tenv` 中的 `point`，返回 `type::ArrayTy(point_record_type)`

## 变量和表达式 Node 说明

### 4. SimpleVar::Translate

`SimpleVar` 表示简单变量（标识符），例如 `x`, `y`, `counter`。

**实现逻辑：**
- 在变量环境 `venv` 中查找变量符号
- 如果未找到，报告错误
- 如果找到，返回变量的值和类型

**示例代码：**
```tiger
let
    var x := 10
    var y := 20
in
    x + y
end
```

**AST 表示：**
- `SimpleVar(loc, sym::Symbol("x"))` → 查找 `venv` 中的 `x`，返回 `tr::ValAndTy(value, type)`

### 5. FieldVar::Translate

`FieldVar` 表示记录字段访问，例如 `person.name`, `record.field`。

**实现逻辑：**
1. 先翻译 `var_`（记录变量）
2. 检查变量类型是否为 `RecordTy`
3. 在记录类型中查找字段 `sym_`
4. 返回字段的值和类型

**示例代码：**
```tiger
let
    type person = {name: string, age: int}
    var p := person {name = "Alice", age = 25}
in
    p.name
end
```

**AST 表示：**
- `FieldVar(loc, SimpleVar("p"), sym::Symbol("name"))` → 访问记录 `p` 的 `name` 字段

### 6. SubscriptVar::Translate

`SubscriptVar` 表示数组下标访问，例如 `arr[0]`, `arr[i]`。

**实现逻辑：**
1. 先翻译 `var_`（数组变量）
2. 翻译 `subscript_`（下标表达式）
3. 检查变量类型是否为 `ArrayTy`
4. 生成数组访问的 LLVM IR
5. 返回数组元素的值和类型

**示例代码：**
```tiger
let
    type int_array = array of int
    var arr := int_array[10] of 0
in
    arr[5]
end
```

**AST 表示：**
- `SubscriptVar(loc, SimpleVar("arr"), IntExp(5))` → 访问数组 `arr` 的第 5 个元素

### 7. VarExp::Translate

`VarExp` 将变量（Var）包装成表达式（Exp），用于在表达式中使用变量。

**实现逻辑：**
- 直接调用 `var_->Translate()` 并返回结果

**示例代码：**
```tiger
let
    var x := 42
in
    x  (* VarExp 包装 SimpleVar *)
end
```

**AST 表示：**
- `VarExp(loc, SimpleVar("x"))` → 将变量 `x` 作为表达式使用

### 8. NilExp::Translate

`NilExp` 表示 `nil` 字面量，用于记录类型的空值。

**实现逻辑：**
- 返回 `nil` 的 LLVM 值（通常是空指针）和 `NilTy` 类型

**示例代码：**
```tiger
let
    type person = {name: string, age: int}
    var p: person := nil
in
    0
end
```

**AST 表示：**
- `NilExp(loc)` → 返回 `nil` 值

### 9. IntExp::Translate

`IntExp` 表示整数字面量，例如 `42`, `100`, `-5`。

**实现逻辑：**
- 创建 LLVM 整数常量
- 返回 `IntTy` 类型

**示例代码：**
```tiger
let
    var x := 42
    var y := 100
in
    x + y
end
```

**AST 表示：**
- `IntExp(loc, 42)` → 返回整数字面量 `42` 的 LLVM 值

### 10. StringExp::Translate

`StringExp` 表示字符串字面量，例如 `"hello"`, `"world"`。

**实现逻辑：**
- 创建全局字符串常量
- 返回 `StringTy` 类型

**示例代码：**
```tiger
let
    var s := "hello"
    var t := "world"
in
    s
end
```

**AST 表示：**
- `StringExp(loc, "hello")` → 返回字符串字面量 `"hello"` 的 LLVM 值

## 完整示例

### 示例 5: 变量和表达式使用
```tiger
let
    type person = {
        name: string,
        age: int
    }
    
    var p := person {name = "Alice", age = 25}
    var name_str := p.name
    var age_val := p.age
in
    age_val
end
```

**Translate 过程：**
1. `SimpleVar("p")` → 查找变量 `p`，返回记录值
2. `FieldVar(SimpleVar("p"), "name")` → 访问 `p.name`，返回字符串值
3. `FieldVar(SimpleVar("p"), "age")` → 访问 `p.age`，返回整数值

### 示例 6: 数组访问
```tiger
let
    type int_array = array of int
    var arr := int_array[5] of 0
    var i := 2
in
    arr[i]
end
```

**Translate 过程：**
1. `SimpleVar("arr")` → 查找数组变量
2. `SimpleVar("i")` → 查找下标变量
3. `SubscriptVar(SimpleVar("arr"), SimpleVar("i"))` → 生成数组访问代码

### 示例 7: 基本字面量
```tiger
let
    var x := 42
    var s := "hello"
    var p: person := nil
in
    x
end
```

**Translate 过程：**
1. `IntExp(42)` → 创建整数常量
2. `StringExp("hello")` → 创建字符串常量
3. `NilExp()` → 创建 nil 值

## 注意事项

1. **类型环境 (tenv)**: Translate 阶段假设所有类型定义已经通过 `TypeDec::Translate` 添加到类型环境中
2. **变量环境 (venv)**: Translate 阶段假设所有变量定义已经添加到变量环境中
3. **ActualTy()**: 使用 `ActualTy()` 来解析类型别名，确保获取实际类型而不是 `NameTy`
4. **错误处理**: 如果类型或变量未定义，会报告错误并使用默认类型
5. **字段类型查找**: `RecordTy` 中的字段类型名称（`field->typ_`）是 `Symbol*`，需要通过 `tenv->Look()` 查找，而不是直接调用 `Translate()`
6. **Var vs Exp**: `Var` 表示左值（可以赋值），`Exp` 表示右值（表达式结果）。`VarExp` 将 `Var` 转换为 `Exp`

