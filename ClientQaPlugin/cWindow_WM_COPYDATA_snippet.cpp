// ============================================================================
// 方案 A：内网测试版 ClientGUI_r.exe WM_COPYDATA 桥接代码片段
// 用途：接收 KzBatchLogin 工具按角色 HWND 定点发来的 QA 测试剧本指令
// 安全约束：用 #ifdef _INTRANET_QA_TEST 宏隔离，仅在内网 QA 测试构建开启，绝不合入正式外网包！
//
// 接入位置 1：D:\Frame\Sources\ClientGUI\cWindow.cpp
//   在 cWindow::WndProc(...) 的 switch(uMsg) 中增加下面的 case WM_COPYDATA 分支，
//   并在文件顶部声明：
//     extern void ExcuteStringGUILua(const char* file, const char* func);
//     （若当前工程已包含声明头文件，则无需重复声明）
//
// 接入位置 2（驱动非阻塞状态机 Tick）：
//   在 ClientGUI.cpp 主循环（如 FrameMove / Render 前后，每秒触发 1~2 次即可）增加：
//     #ifdef _INTRANET_QA_TEST
//     static DWORD s_dwLastQaTick = 0;
//     DWORD dwNowQa = ::GetTickCount();
//     if (dwNowQa - s_dwLastQaTick >= 500) {
//         s_dwLastQaTick = dwNowQa;
//         ExcuteStringGUILua("script\\qa_test\\qa_runner.lua", "QA_Tick()");
//     }
//     #endif
// ============================================================================

#ifdef _INTRANET_QA_TEST
	case WM_COPYDATA:
		{
			const COPYDATASTRUCT* pCds = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
			if (pCds != NULL && pCds->dwData == 0x4B5A5141UL && pCds->lpData != NULL && pCds->cbData > 0)
			{
				if (!GetcWindow()->IsLoadingMode())
				{
					std::string raw(reinterpret_cast<const char*>(pCds->lpData), pCds->cbData);
					// 去掉末尾 '\0'
					size_t nulPos = raw.find('\0');
					if (nulPos != std::string::npos)
					{
						raw.resize(nulPos);
					}

					// 安全转义单引号与反斜杠，交给 script\qa_test\qa_runner.lua 统一分发
					std::string escaped;
					escaped.reserve(raw.size() + 16);
					for (size_t i = 0; i < raw.size(); ++i)
					{
						if (raw[i] == '\\' || raw[i] == '\'')
						{
							escaped.push_back('\\');
						}
						escaped.push_back(raw[i]);
					}

					std::string luaCall = "QA_OnExternalCommand('" + escaped + "')";
					ExcuteStringGUILua("script\\qa_test\\qa_runner.lua", luaCall.c_str());
					return 0x51414F4BUL; // 'QAOK' 应答给 KzBatchLogin
				}
			}
			break;
		}
#endif
