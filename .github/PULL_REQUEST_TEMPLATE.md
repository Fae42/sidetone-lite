## 改动说明 / Summary

- 简述本次 PR 的改动目的与核心变化。

## 关联 Issue / Related Issue

- Fixes #

## 验证清单 / Checklist

- [ ] `powershell -NoProfile -ExecutionPolicy Bypass -File ./build.ps1` 编译通过（0 警告 0 错误）
- [ ] `powershell -NoProfile -ExecutionPolicy Bypass -File ./test.ps1` 全部测试通过
- [ ] 修改 DSP / 管线 / 配置逻辑时已补充或更新 `tests/tests.cpp`
- [ ] 未引入额外第三方运行时、后台服务、联网行为或明显体积膨胀
