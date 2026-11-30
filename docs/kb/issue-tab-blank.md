# 问题：打开第二个同名连接，新标签是空白的（并行会话 / 实例 id）

## 现象

双击已经打开的服务器，会新开一个标签，但新标签里没有任何输出，提示符也不出现。

## 根因

标签和会话是**按数组下标**关联的：

```cpp
if (wparam == kTimerPump) {
  for (size_t i = 0; i < views_.size() && i < app_->sessions().size(); ++i) {
    if (app_->sessions()[i]->pump()) views_[i]->notify_output();
  }
}
```

但 `sessions_` 里可能残留刚关闭、连接线程还没退出的条目，它的下标和 `views_` 对不上，
于是输出泵读错了会话。

## 修法

给每个 Session 加**实例 id**（`<server_id>#<毫秒时间戳>`），所有按实例区分的地方一律用它：

- `Session::id()` 仍是 server id，用于查配置
- `Session::instance_id()` 标识这一次连接
- `MainWindow` 维护 `view_instances_`（与 `views_` 平行的实例 id 列表）
- 泵循环改成 `app_->find_instance(view_instances_[i])`

顺带解决标签命名：同名服务器的第二个标签显示 `bytevirt (2)`，编号按当前标签数算。

## 教训

**任何时候都不要用"第几个"去跨容器索引对象**。要么用 id 查，要么把两个容器合成一个。
