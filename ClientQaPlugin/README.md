# 客户端内网 QA 插件化剧本架构说明（编译一次，永久扩展 + 一键加密）

`CreateGUIView.cpp` 现已升级为 **通用插件目录自动扫描 + 透明内存解密加载器**：
- **客户端只编这一次**：以后在 `ClientQaPlugin\`（或 `ClientQaPlugin\modules\`）里新增任意多个 `.lua`（如 `qa_answer.lua`、`qa_ask.lua`），**永远不用再改 `CreateGUIView.cpp` 或重编客户端**。
- **游戏客户端目录零污染**：剧本与日志全部留在工具目录下，不向游戏目录拷贝或写入任何文件；不用工具的同事运行客户端完全无感。
- **明文开发 + 密文分发无缝兼容**：你本地用明文调试热加载，发给同事前双击一键加密成 `"KZLE"` 密文，客户端自动在内存解密执行，磁盘绝不落明文。

---

## 一、客户端接入（仅做一次）
1. [d:\kz_tool\cWindow.cpp](file:///d:/kz_tool/cWindow.cpp) → 覆盖客户端 `Sources\ClientGUI\cWindow.cpp`（若之前已覆盖过则不用重复覆盖）
2. [d:\kz_tool\CreateGUIView.cpp](file:///d:/kz_tool/CreateGUIView.cpp) → 覆盖客户端 `Module\GUIView\CreateGUIView.cpp`
3. 编译内网测试版 `GUIView` 与 `ClientGUI_r.exe`。

> 发布正式外网包前，把两份文件里的 `#define KZ_ENABLE_INTRANET_QA_BRIDGE 1` 改为 `0`（或用 Git/SVN 还原）即可彻底关闭。

---

## 二、如何新增功能脚本（例如 `qa_answer.lua`、`qa_ask.lua`）
直接把新的 `.lua`（保持 GBK 编码）放进 `ClientQaPlugin\` 或 `ClientQaPlugin\modules\`，在文件里往全局表 `QA_SCENARIOS` 注册函数即可：

```lua
-- ClientQaPlugin\qa_answer.lua
QA_SCENARIOS["qa_answer"] = function()
    QA_Log("正在执行自动答题模块...")
    -- 可直接调用 qa_runner.lua 中的 QA_GetMapName / QA_GetPos / QA_LongMoveTo / QA_InteractNpcByName / QA_Wait / QA_Stop
    QA_Wait(2)
end
```

无需修改 `CreateGUIView.cpp`，甚至无需修改 `qa_runner.lua`！在工具的 **流程设置** 里把剧本名填成 `qa_answer` 点 **立即试跑选中** 就会自动扫描加载并执行。

---

## 三、如何加密 Lua 脚本分发给同事
1. 本地日常开发继续维护 `ClientQaPlugin\` 里的明文 `.lua`。
2. 需要分发时，双击运行 [一键加密发布脚本.bat](file:///d:/kz_tool/ClientQaPlugin/一键加密发布脚本.bat)（内部调用 [EncryptLua.ps1](file:///d:/kz_tool/ClientQaPlugin/EncryptLua.ps1)）。
3. 加密结果会输出到 `d:\kz_tool\ClientQaPlugin_Encrypted\`（绝不覆盖你的原明文文件）。
4. 分发时把 `KzBatchLogin.exe` 和加密后的目录（改名为 `ClientQaPlugin` 放在 exe 同级目录）打包发给同事即可；文件头带 `KZLE` 魔数，用记事本打开全是不可读乱码，客户端运行自动在内存解密并清零缓冲。
