#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <vector>
#include <string>
#include <deque>
#include "NetProto/Encrypt.h"

// 《抗战》服务端信息（由 SelectServer 的 QueryGame() 返回或手动指定）
struct KzServerEntry
{
    CString name;          // 如: 抗战超前体验服务器
    CString rawKey;        // 如: Game_抗战超前体验服务器
    CString ip;            // 游戏服 IP
    int     gamePort;      // 游戏服端口 (默认 10002)
    long    gameFlag;      // 网络标志
    CString version;       // 服务器版本号
    CString onlineInfo;    // 人数/状态信息

    KzServerEntry()
        : gamePort(10002)
        , gameFlag(0)
    {
    }
};

// 会话事件回调（用于将实时日志与下行协议抓包上报给调度器/调试面板）
class IKzSessionLogCallback
{
public:
    virtual ~IKzSessionLogCallback() {}
    virtual void OnProtocolLog(const CString& msg) = 0;
    virtual void OnProtocolPacket(UINT cmdId, const CString& summary) { UNREFERENCED_PARAMETER(cmdId); UNREFERENCED_PARAMETER(summary); }
};

// 全局协议层实时遥测快照（供压测监控面板每秒读取）
struct KzTelemetrySnapshot
{
    LONG totalTxPackets;
    LONG totalRxPackets;
    LONG lastRttMs;
    LONG avgRttMs;
    LONG rttSamples;

    KzTelemetrySnapshot()
        : totalTxPackets(0)
        , totalRxPackets(0)
        , lastRttMs(0)
        , avgRttMs(0)
        , rttSamples(0)
    {
    }
};

// ============================================================================
// 《抗战》原生 TCP 协议客户端
// 严格对齐 D:\Frame\Module\net (cSend / cClient / Encrypt / zlib) 与
// D:\Frame\Sources\Db1 (Cmd_Login / Cmd_Select / Cmd_Enter)
// ============================================================================
class KzProtocolClient
{
public:
    KzProtocolClient();
    ~KzProtocolClient();

    // 全局 Winsock 初始化与清理（在 App 启动/退出时调用）
    static bool GlobalInit();
    static void GlobalCleanup();

    // 全局压测遥测统计与下行报文抓包开关
    static KzTelemetrySnapshot GetGlobalTelemetry();
    static void ResetGlobalTelemetry();
    static void SetPacketCaptureEnabled(bool enabled);
    static bool IsPacketCaptureEnabled();

    // 工具：连接 SelectServer (默认端口 10003) 并执行 QueryGame() 拉取在线区服列表
    static bool QueryGameServers(
        const CString& selectIp,
        int selectPort,
        int timeoutMs,
        std::vector<KzServerEntry>& outServers,
        CString& outErrMsg);

    // 设置日志回调（可选）
    void SetLogCallback(IKzSessionLogCallback* pCallback);

    // 1. 连接游戏服并完成加密握手 (Msg_Net_QueryEncodeLogin -> Msg_Net_EncodeLogin)
    bool ConnectAndHandshake(
        const CString& gameIp,
        int gamePort,
        int timeoutMs,
        volatile LONG* pGlobalCancel,
        volatile LONG* pLocalCancel,
        CString& outErrMsg);

    // 2. 请求 LinkID (Cmd_Login: QueryIDServer())
    bool QueryId(
        int timeoutMs,
        volatile LONG* pGlobalCancel,
        volatile LONG* pLocalCancel,
        int& outLinkId,
        CString& outErrMsg);

    // 3. 登录账号 (Cmd_Login: Login(...))
    bool LoginAccount(
        const CString& account,
        const CString& password,
        const CString& plate,
        int timeoutMs,
        volatile LONG* pGlobalCancel,
        volatile LONG* pLocalCancel,
        CString& outErrMsg);

    // 4. 查询账号下角色列表 (Cmd_Select: QueryAccountChar())
    bool QueryAccountChars(
        int timeoutMs,
        volatile LONG* pGlobalCancel,
        volatile LONG* pLocalCancel,
        std::vector<CString>& outRoleNames,
        CString& outErrMsg);

    // 5. 选择角色 (Cmd_Select: SelectChar('角色名',''))
    bool SelectRole(
        const CString& roleName,
        const CString& clientVersion,
        int timeoutMs,
        volatile LONG* pGlobalCancel,
        volatile LONG* pLocalCancel,
        CString& outErrMsg);

    // 6. 进入游戏世界 (Cmd_Enter: EnterGame())
    bool EnterGame(
        int timeoutMs,
        volatile LONG* pGlobalCancel,
        volatile LONG* pLocalCancel,
        CString& outErrMsg);

    // 7. 保持角色在线循环：定时发送 Msg_Net_Ping 并持续接收处理服务器消息（含动态换密 Msg_Net_ChangeEncode）
    //    返回 true 表示由用户主动下线；返回 false 表示服务器断线或报错（原因写入 outDisconnectReason）
    bool KeepOnlineLoop(
        volatile LONG* pGlobalCancel,
        volatile LONG* pLocalCancel,
        CString& outDisconnectReason);

    // 主动关闭 TCP 连接（使角色安全下线）
    void Close();

    // 线程安全发送单条自定义测试协议命令（供内网接口调试与定时调度器调用）
    bool SendCustomCommand(UINT cmdId, const CString& cmdText);

    bool IsConnected() const { return m_sock != INVALID_SOCKET; }
    int  GetLinkId() const { return m_linkId; }

    // 编码转换工具（Unicode <-> GBK CP936）
    static std::string WideToGbk(const CString& str);
    static CString     GbkToWide(const std::string& gbk);

private:
    bool IsCancelled(volatile LONG* pGlobalCancel, volatile LONG* pLocalCancel) const;
    bool ConnectTcp(const CString& ip, int port, int timeoutMs, volatile LONG* pGlobalCancel, volatile LONG* pLocalCancel, CString& outErrMsg);

    bool SendAll(const char* data, int len);
    bool SendFramedMsg(const void* msgData, DWORD msgLen, bool useEncrypt);
    bool SendCmd(UINT cmdId, const std::string& luaCmdGbk);
    bool SendPing();

    // 接收并拆包（支持 Pack_Flag 0x80000000 + zlib 解压 + Group 多消息解包）
    // 返回 false 表示连接断开或协议错误
    bool PollAndDispatch(int waitMs, CString& outErrMsg);
    bool HandleInnerMsg(const char* data, DWORD len, CString& outErrMsg);

    // 等待指定的 func_xxx 输出回复
    bool WaitForFuncOutput(
        const std::string& expectedFuncPrefix,
        bool ignoreSending,
        int timeoutMs,
        volatile LONG* pGlobalCancel,
        volatile LONG* pLocalCancel,
        std::string& outLineGbk,
        CString& outErrMsg);

    static bool ExtractOutputPayload(const std::string& cmdText, std::string& outPayload);
    static std::string EscapeLuaSingleQuote(const std::string& s);
    static std::string GetFirstToken(const std::string& s, std::string& outRest);
    static CString FormatServerErrorReason(DWORD reasonCode);
    std::string GetLocalIpString() const;
    void EmitLog(const CString& msg);

private:
    SOCKET                   m_sock;
    CRITICAL_SECTION         m_sendCs;
    CEncrypt                 m_encrypt;
    bool                     m_sendEncode;
    bool                     m_recvGroup;
    bool                     m_recvPackLarge;
    bool                     m_handshakeDone;
    bool                     m_disconnectedByServer;
    CString                  m_serverErrorText;
    int                      m_linkId;

    std::vector<char>        m_recvBuf;
    std::deque<std::string>  m_outputQueue; // 已解包的 Output([[...]]) 原始 GBK 文本队列
    IKzSessionLogCallback*   m_pLogCallback;
};
