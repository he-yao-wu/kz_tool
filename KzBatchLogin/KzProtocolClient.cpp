#include "stdafx.h"
#include "KzProtocolClient.h"
#include <mmsystem.h>
#include <sstream>

extern "C"
{
#include "zlib/zlib.h"
}

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")

namespace
{
    // 与 D:\Frame\Module\net\iNet.h / MsgSelf.h / cNetMsg.h 完全一致
    const DWORD KZ_PACK_FLAG = 0x80000000;

    enum KzNetMsgType
    {
        KZ_MSG_IDLE               = 10,
        KZ_MSG_QUERY_ENCODE_LOGIN = 11,
        KZ_MSG_ENCODE_LOGIN       = 12,
        KZ_MSG_CHANGE_ENCODE      = 13,
        KZ_MSG_CHANGE_ENCODE_OK   = 14,
        KZ_MSG_ERROR_TO_CLIENT    = 15,
        KZ_MSG_PING               = 16,

        // 与 D:\Frame\Sources\Frame\cMsgEx.cpp 完全一致 (c_nMsgChatStart = 1001)
        KZ_MSG_ERROR              = 1001,
        KZ_MSG_EXCEPTION          = 1002,
        KZ_MSG_OUT                = 1003,
        KZ_MSG_CMD                = 1004
    };

    // 与 D:\Frame\Sources\Frame\cmdFrame.h / Common\cmdall.h / AppCommon\cmdapp.h 完全一致
    enum KzCmdId
    {
        KZ_CMD_SEL_SECTION = 21, // Cmd_System(20) + 1
        KZ_CMD_LOGIN       = 42, // Cmd_Login
        KZ_CMD_SELECT      = 43, // Cmd_Select
        KZ_CMD_ENTER       = 44, // Cmd_Enter
        KZ_CMD_LEAVE       = 45  // Cmd_Leave
    };

    // 严格保持 MSVC x86 默认对齐，与服务端结构体字节布局完全一致
    struct KzMsgHeader
    {
        WORD wType;
        WORD wID;
    };

    struct KzMsgIdle : public KzMsgHeader
    {
        DWORD nouse[2];
    };

    struct KzMsgQueryEncodeLogin : public KzMsgHeader
    {
        DWORD nouse[2];
    };

    struct KzMsgEncodeLogin : public KzMsgHeader
    {
        int  encodeTypeId;
        char encodeKey[17];
    };

    struct KzMsgChangeEncode : public KzMsgHeader
    {
        int  encodeTypeId;
        char encodeKey[17];
    };

    struct KzMsgChangeEncodeOK : public KzMsgHeader
    {
        DWORD nouse[2];
    };

    struct KzMsgErrorToClient : public KzMsgHeader
    {
        DWORD eReason;
        int   nErrorCode;
        int   nTimeForbid;
    };

    struct KzMsgPing : public KzMsgHeader
    {
        DWORD timePing;
        DWORD nouse[2];
    };

    struct KzMsgCmdFixed : public KzMsgHeader
    {
        UINT cmd;
        char szChat[1];
    };

    const char* const KZ_INIT_ENCODE_KEY = "www.pk1937.com";

    // 全局无锁原子统计计数器（跨所有在线连接实时汇总）
    volatile LONG g_txPackets      = 0;
    volatile LONG g_rxPackets      = 0;
    volatile LONG g_lastRttMs      = 0;
    volatile LONG g_rttSumMs       = 0;
    volatile LONG g_rttSamples     = 0;
    volatile LONG g_captureEnabled = 0;

    // 编译期校验结构体大小与 D:\Frame\Module\net\MsgSelf.h 完全一致
    typedef char AssertMsgHeaderSize[(sizeof(KzMsgHeader) == 4) ? 1 : -1];
    typedef char AssertMsgQuerySize[(sizeof(KzMsgQueryEncodeLogin) == 12) ? 1 : -1];
    typedef char AssertMsgEncodeSize[(sizeof(KzMsgEncodeLogin) == 28) ? 1 : -1];
    typedef char AssertMsgPingSize[(sizeof(KzMsgPing) == 16) ? 1 : -1];
    typedef char AssertMsgCmdSize[(sizeof(KzMsgCmdFixed) == 12) ? 1 : -1];
}

KzProtocolClient::KzProtocolClient()
    : m_sock(INVALID_SOCKET)
    , m_sendEncode(true)
    , m_recvGroup(true)
    , m_recvPackLarge(true)
    , m_handshakeDone(false)
    , m_disconnectedByServer(false)
    , m_linkId(0)
    , m_pLogCallback(NULL)
{
    ::InitializeCriticalSection(&m_sendCs);
}

KzProtocolClient::~KzProtocolClient()
{
    Close();
    ::DeleteCriticalSection(&m_sendCs);
}

bool KzProtocolClient::GlobalInit()
{
    WSADATA wsaData;
    return (::WSAStartup(MAKEWORD(2, 2), &wsaData) == 0);
}

void KzProtocolClient::GlobalCleanup()
{
    ::WSACleanup();
}

KzTelemetrySnapshot KzProtocolClient::GetGlobalTelemetry()
{
    KzTelemetrySnapshot snap;
    snap.totalTxPackets = ::InterlockedCompareExchange(&g_txPackets, 0, 0);
    snap.totalRxPackets = ::InterlockedCompareExchange(&g_rxPackets, 0, 0);
    snap.lastRttMs      = ::InterlockedCompareExchange(&g_lastRttMs, 0, 0);
    snap.rttSamples     = ::InterlockedCompareExchange(&g_rttSamples, 0, 0);
    LONG sumMs          = ::InterlockedCompareExchange(&g_rttSumMs, 0, 0);
    snap.avgRttMs       = (snap.rttSamples > 0) ? (sumMs / snap.rttSamples) : 0;
    return snap;
}

void KzProtocolClient::ResetGlobalTelemetry()
{
    ::InterlockedExchange(&g_txPackets, 0);
    ::InterlockedExchange(&g_rxPackets, 0);
    ::InterlockedExchange(&g_lastRttMs, 0);
    ::InterlockedExchange(&g_rttSumMs, 0);
    ::InterlockedExchange(&g_rttSamples, 0);
}

void KzProtocolClient::SetPacketCaptureEnabled(bool enabled)
{
    ::InterlockedExchange(&g_captureEnabled, enabled ? 1 : 0);
}

bool KzProtocolClient::IsPacketCaptureEnabled()
{
    return (::InterlockedCompareExchange(&g_captureEnabled, 0, 0) != 0);
}

void KzProtocolClient::SetLogCallback(IKzSessionLogCallback* pCallback)
{
    m_pLogCallback = pCallback;
}

void KzProtocolClient::EmitLog(const CString& msg)
{
    if (m_pLogCallback != NULL)
    {
        m_pLogCallback->OnProtocolLog(msg);
    }
}

std::string KzProtocolClient::WideToGbk(const CString& str)
{
    if (str.IsEmpty())
    {
        return std::string();
    }
    int len = ::WideCharToMultiByte(936, 0, str, str.GetLength(), NULL, 0, NULL, NULL);
    if (len <= 0)
    {
        return std::string();
    }
    std::string out(len, '\0');
    ::WideCharToMultiByte(936, 0, str, str.GetLength(), &out[0], len, NULL, NULL);
    return out;
}

CString KzProtocolClient::GbkToWide(const std::string& gbk)
{
    if (gbk.empty())
    {
        return _T("");
    }
    int len = ::MultiByteToWideChar(936, 0, gbk.c_str(), static_cast<int>(gbk.size()), NULL, 0);
    if (len <= 0)
    {
        return _T("");
    }
    CString out;
    LPTSTR pBuf = out.GetBuffer(len + 1);
    ::MultiByteToWideChar(936, 0, gbk.c_str(), static_cast<int>(gbk.size()), pBuf, len);
    pBuf[len] = _T('\0');
    out.ReleaseBuffer(len);
    return out;
}

std::string KzProtocolClient::EscapeLuaSingleQuote(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (size_t i = 0; i < s.size(); ++i)
    {
        char ch = s[i];
        if (ch == '\\' || ch == '\'')
        {
            out.push_back('\\');
        }
        out.push_back(ch);
    }
    return out;
}

std::string KzProtocolClient::GetFirstToken(const std::string& s, std::string& outRest)
{
    size_t pos = 0;
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n'))
    {
        ++pos;
    }
    size_t start = pos;
    while (pos < s.size() && s[pos] != ' ' && s[pos] != '\t' && s[pos] != '\r' && s[pos] != '\n')
    {
        ++pos;
    }
    std::string tok = s.substr(start, pos - start);
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t'))
    {
        ++pos;
    }
    outRest = (pos < s.size()) ? s.substr(pos) : std::string();
    return tok;
}

CString KzProtocolClient::FormatServerErrorReason(DWORD reasonCode)
{
    static const LPCTSTR kReasons[] = {
        _T("无错误"),
        _T("系统检测到断线"),
        _T("发送buffer太大"),
        _T("发送消息超过上限"),
        _T("加密校验错误"),
        _T("消息发送太快"),
        _T("单条消息太大"),
        _T("接收打包消息太大"),
        _T("接收解压错误"),
        _T("接收解大包错误"),
        _T("接收解组错误"),
        _T("长时间没有消息发送"),
        _T("连接后长时间没有消息"),
        _T("网络异常断开"),
        _T("写错误"),
        _T("读错误"),
        _T("绑定端口错误"),
        _T("无效IP"),
        _T("月卡到期或点数不足"),
        _T("地图服务器意外断开"),
        _T("地图服务器尚未准备好"),
        _T("正常离开"),
        _T("系统发现异常被迫下线"),
        _T("角色数据错误"),
        _T("检测到加速器"),
        _T("角色等待完毕"),
        _T("服务器关闭"),
        _T("账号在另一处登录被顶下线"),
        _T("客户端版本或状态异常"),
        _T("反外挂断开")
    };
    if (reasonCode < _countof(kReasons))
    {
        return kReasons[reasonCode];
    }
    CString s;
    s.Format(_T("服务器断开(错误码=%u)"), reasonCode);
    return s;
}

bool KzProtocolClient::IsCancelled(volatile LONG* pGlobalCancel, volatile LONG* pLocalCancel) const
{
    if (pGlobalCancel != NULL && ::InterlockedCompareExchange(pGlobalCancel, 0, 0) != 0)
    {
        return true;
    }
    if (pLocalCancel != NULL && ::InterlockedCompareExchange(pLocalCancel, 0, 0) != 0)
    {
        return true;
    }
    return false;
}

void KzProtocolClient::Close()
{
    ::EnterCriticalSection(&m_sendCs);
    if (m_sock != INVALID_SOCKET)
    {
        ::shutdown(m_sock, SD_BOTH);
        ::closesocket(m_sock);
        m_sock = INVALID_SOCKET;
    }
    ::LeaveCriticalSection(&m_sendCs);

    m_recvBuf.clear();
    m_outputQueue.clear();
    m_handshakeDone = false;
    m_disconnectedByServer = false;
    m_linkId = 0;
}

bool KzProtocolClient::SendCustomCommand(UINT cmdId, const CString& cmdText)
{
    if (m_sock == INVALID_SOCKET || cmdText.IsEmpty())
    {
        return false;
    }
    std::string gbk = WideToGbk(cmdText);
    return SendCmd(cmdId, gbk);
}

bool KzProtocolClient::ConnectTcp(
    const CString& ip,
    int port,
    int timeoutMs,
    volatile LONG* pGlobalCancel,
    volatile LONG* pLocalCancel,
    CString& outErrMsg)
{
    Close();

    std::string ipAnsi = WideToGbk(ip);
    if (ipAnsi.empty() || port <= 0 || port > 65535)
    {
        outErrMsg = _T("服务器 IP 或端口配置无效");
        return false;
    }

    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
    {
        outErrMsg.Format(_T("创建 Socket 失败 (WSA=%d)"), ::WSAGetLastError());
        return false;
    }

    // 解析 IP 或主机名
    sockaddr_in addr;
    ZeroMemory(&addr, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port));
    addr.sin_addr.s_addr = ::inet_addr(ipAnsi.c_str());
    if (addr.sin_addr.s_addr == INADDR_NONE)
    {
        hostent* he = ::gethostbyname(ipAnsi.c_str());
        if (he == NULL || he->h_addr_list[0] == NULL)
        {
            ::closesocket(s);
            outErrMsg.Format(_T("无法解析服务器地址: %s"), static_cast<LPCTSTR>(ip));
            return false;
        }
        memcpy(&addr.sin_addr, he->h_addr_list[0], sizeof(addr.sin_addr));
    }

    // 切换为非阻塞以支持可取消的超时连接
    u_long nonBlocking = 1;
    ::ioctlsocket(s, FIONBIO, &nonBlocking);

    int ret = ::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    if (ret == SOCKET_ERROR)
    {
        int err = ::WSAGetLastError();
        if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS)
        {
            ::closesocket(s);
            outErrMsg.Format(_T("连接 %s:%d 失败 (WSA=%d)"), static_cast<LPCTSTR>(ip), port, err);
            return false;
        }

        DWORD startTick = ::GetTickCount();
        bool connected = false;
        while (true)
        {
            if (IsCancelled(pGlobalCancel, pLocalCancel))
            {
                ::closesocket(s);
                outErrMsg = _T("用户取消");
                return false;
            }

            DWORD elapsed = ::GetTickCount() - startTick;
            if (static_cast<int>(elapsed) >= timeoutMs)
            {
                ::closesocket(s);
                outErrMsg.Format(_T("连接 %s:%d 超时 (%d ms)"), static_cast<LPCTSTR>(ip), port, timeoutMs);
                return false;
            }

            fd_set wfds, efds;
            FD_ZERO(&wfds);
            FD_ZERO(&efds);
            FD_SET(s, &wfds);
            FD_SET(s, &efds);

            timeval tv;
            tv.tv_sec = 0;
            tv.tv_usec = 100 * 1000; // 100ms 切片响应取消

            int sel = ::select(0, NULL, &wfds, &efds, &tv);
            if (sel > 0)
            {
                int soErr = 0;
                int soLen = sizeof(soErr);
                ::getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &soLen);
                if (FD_ISSET(s, &efds) || soErr != 0)
                {
                    ::closesocket(s);
                    outErrMsg.Format(_T("连接 %s:%d 被拒绝或失败 (WSA=%d)"), static_cast<LPCTSTR>(ip), port, soErr);
                    return false;
                }
                if (FD_ISSET(s, &wfds))
                {
                    connected = true;
                    break;
                }
            }
            else if (sel == SOCKET_ERROR)
            {
                int selErr = ::WSAGetLastError();
                ::closesocket(s);
                outErrMsg.Format(_T("连接检测异常 (WSA=%d)"), selErr);
                return false;
            }
        }

        if (!connected)
        {
            ::closesocket(s);
            outErrMsg = _T("连接失败");
            return false;
        }
    }

    // 启用 TCP_NODELAY 降低登录命令延迟
    BOOL noDelay = TRUE;
    ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));

    m_sock = s;
    return true;
}

std::string KzProtocolClient::GetLocalIpString() const
{
    if (m_sock == INVALID_SOCKET)
    {
        return "127.0.0.1";
    }
    sockaddr_in localAddr;
    int addrLen = sizeof(localAddr);
    if (::getsockname(m_sock, reinterpret_cast<sockaddr*>(&localAddr), &addrLen) == 0)
    {
        const char* ipStr = ::inet_ntoa(localAddr.sin_addr);
        if (ipStr != NULL && ipStr[0] != '\0')
        {
            return std::string(ipStr);
        }
    }
    return "127.0.0.1";
}

bool KzProtocolClient::SendAll(const char* data, int len)
{
    if (m_sock == INVALID_SOCKET || data == NULL || len <= 0)
    {
        return false;
    }

    int sentTotal = 0;
    DWORD startTick = ::GetTickCount();
    while (sentTotal < len)
    {
        int n = ::send(m_sock, data + sentTotal, len - sentTotal, 0);
        if (n > 0)
        {
            sentTotal += n;
            continue;
        }

        int err = ::WSAGetLastError();
        if (err == WSAEWOULDBLOCK)
        {
            if (::GetTickCount() - startTick > 10000)
            {
                return false;
            }
            fd_set wfds;
            FD_ZERO(&wfds);
            FD_SET(m_sock, &wfds);
            timeval tv = { 0, 50 * 1000 };
            ::select(0, NULL, &wfds, NULL, &tv);
            continue;
        }
        return false;
    }
    return true;
}

bool KzProtocolClient::SendFramedMsg(const void* msgData, DWORD msgLen, bool useEncrypt)
{
    if (msgData == NULL || msgLen == 0)
    {
        return false;
    }

    ::EnterCriticalSection(&m_sendCs);
    if (m_sock == INVALID_SOCKET)
    {
        ::LeaveCriticalSection(&m_sendCs);
        return false;
    }

    std::vector<char> packet(sizeof(DWORD) + msgLen);
    memcpy(&packet[0], &msgLen, sizeof(DWORD));

    if (useEncrypt)
    {
        if (!m_encrypt.Encrypt(
                const_cast<char*>(reinterpret_cast<const char*>(msgData)),
                &packet[sizeof(DWORD)],
                static_cast<int>(msgLen)))
        {
            ::LeaveCriticalSection(&m_sendCs);
            return false;
        }
    }
    else
    {
        memcpy(&packet[sizeof(DWORD)], msgData, msgLen);
    }

    bool ok = SendAll(&packet[0], static_cast<int>(packet.size()));
    ::LeaveCriticalSection(&m_sendCs);

    if (ok)
    {
        ::InterlockedIncrement(&g_txPackets);
    }
    return ok;
}

bool KzProtocolClient::SendCmd(UINT cmdId, const std::string& luaCmdGbk)
{
    // 与 D:\Frame\Sources\Frame\Msg.h MSGEX 宏完全一致的长度对齐公式
    DWORD msgSize = (static_cast<DWORD>(sizeof(KzMsgCmdFixed) + luaCmdGbk.size() + 3)) & 0xfffffffc;
    std::vector<char> buf(msgSize, 0);

    KzMsgCmdFixed* pCmd = reinterpret_cast<KzMsgCmdFixed*>(&buf[0]);
    pCmd->wType = KZ_MSG_CMD;
    pCmd->wID   = 0;
    pCmd->cmd   = cmdId;
    if (!luaCmdGbk.empty())
    {
        memcpy(pCmd->szChat, luaCmdGbk.c_str(), luaCmdGbk.size());
    }

    return SendFramedMsg(&buf[0], msgSize, m_sendEncode);
}

bool KzProtocolClient::SendPing()
{
    KzMsgPing ping;
    ZeroMemory(&ping, sizeof(ping));
    ping.wType    = KZ_MSG_PING;
    ping.wID      = 0;
    ping.timePing = ::timeGetTime();
    return SendFramedMsg(&ping, sizeof(ping), m_sendEncode);
}

bool KzProtocolClient::ExtractOutputPayload(const std::string& cmdText, std::string& outPayload)
{
    // 匹配服务端 ostreamCmdHelp 发回的 Output([[...]])
    const std::string prefixBracket = "Output([[";
    size_t pos = cmdText.find(prefixBracket);
    if (pos != std::string::npos)
    {
        size_t start = pos + prefixBracket.size();
        size_t end = cmdText.rfind("]])");
        if (end != std::string::npos && end >= start)
        {
            outPayload = cmdText.substr(start, end - start);
            return true;
        }
    }

    // 兼容 Output("...") 或 Output('...')
    const std::string prefixDQuote = "Output(\"";
    pos = cmdText.find(prefixDQuote);
    if (pos != std::string::npos)
    {
        size_t start = pos + prefixDQuote.size();
        size_t end = cmdText.rfind("\")");
        if (end != std::string::npos && end >= start)
        {
            outPayload = cmdText.substr(start, end - start);
            return true;
        }
    }

    const std::string prefixSQuote = "Output('";
    pos = cmdText.find(prefixSQuote);
    if (pos != std::string::npos)
    {
        size_t start = pos + prefixSQuote.size();
        size_t end = cmdText.rfind("')");
        if (end != std::string::npos && end >= start)
        {
            outPayload = cmdText.substr(start, end - start);
            return true;
        }
    }

    return false;
}

bool KzProtocolClient::HandleInnerMsg(const char* data, DWORD len, CString& outErrMsg)
{
    if (data == NULL || len < sizeof(KzMsgHeader))
    {
        return true;
    }

    ::InterlockedIncrement(&g_rxPackets);
    const KzMsgHeader* pHdr = reinterpret_cast<const KzMsgHeader*>(data);
    switch (pHdr->wType)
    {
    case KZ_MSG_IDLE:
        return true;

    case KZ_MSG_PING:
        {
            if (len >= sizeof(KzMsgPing))
            {
                const KzMsgPing* pPing = reinterpret_cast<const KzMsgPing*>(data);
                DWORD nowMs = ::timeGetTime();
                if (nowMs >= pPing->timePing)
                {
                    LONG rtt = static_cast<LONG>((nowMs - pPing->timePing) / 2);
                    if (rtt >= 0 && rtt < 60000)
                    {
                        ::InterlockedExchange(&g_lastRttMs, rtt);
                        ::InterlockedExchangeAdd(&g_rttSumMs, rtt);
                        ::InterlockedIncrement(&g_rttSamples);
                    }
                }
            }
            return true;
        }

    case KZ_MSG_ENCODE_LOGIN:
        {
            if (len < sizeof(KzMsgEncodeLogin))
            {
                outErrMsg = _T("收到异常长度的密钥握手包");
                return false;
            }
            KzMsgEncodeLogin msg;
            memcpy(&msg, data, sizeof(msg));

            char* pPayload = reinterpret_cast<char*>(&msg) + sizeof(KzMsgHeader);
            int payloadLen = static_cast<int>(sizeof(KzMsgEncodeLogin) - sizeof(KzMsgHeader));
            std::vector<char> decrypted(payloadLen, 0);

            // 使用初始密钥解密服务端下发的随机加密类型与密钥
            if (!m_encrypt.Decrypt(pPayload, &decrypted[0], payloadLen))
            {
                outErrMsg = _T("解密服务端初始握手密钥失败");
                return false;
            }
            memcpy(pPayload, &decrypted[0], payloadLen);
            msg.encodeKey[16] = '\0';

            if (!m_encrypt.MakeKey(static_cast<CEncrypt::EncryptEnum>(msg.encodeTypeId), msg.encodeKey))
            {
                outErrMsg.Format(_T("服务端下发了不支持的加密算法编号: %d"), msg.encodeTypeId);
                return false;
            }
            m_handshakeDone = true;
            return true;
        }

    case KZ_MSG_CHANGE_ENCODE:
        {
            if (len < sizeof(KzMsgChangeEncode))
            {
                return true;
            }
            KzMsgChangeEncode msg;
            memcpy(&msg, data, sizeof(msg));

            char* pPayload = reinterpret_cast<char*>(&msg) + sizeof(KzMsgHeader);
            int payloadLen = static_cast<int>(sizeof(KzMsgChangeEncode) - sizeof(KzMsgHeader));
            std::vector<char> decrypted(payloadLen, 0);
            if (!m_encrypt.Decrypt(pPayload, &decrypted[0], payloadLen))
            {
                outErrMsg = _T("动态更换密钥解密失败");
                return false;
            }
            memcpy(pPayload, &decrypted[0], payloadLen);
            msg.encodeKey[16] = '\0';

            // 严格对齐 cClient.cpp:359-362：在发包锁保护下先用旧密钥发 ChangeEncodeOK，再切换新密钥
            ::EnterCriticalSection(&m_sendCs);
            KzMsgChangeEncodeOK okMsg;
            ZeroMemory(&okMsg, sizeof(okMsg));
            okMsg.wType = KZ_MSG_CHANGE_ENCODE_OK;
            okMsg.wID   = 0;
            SendFramedMsg(&okMsg, sizeof(okMsg), m_sendEncode);
            m_encrypt.MakeKey(static_cast<CEncrypt::EncryptEnum>(msg.encodeTypeId), msg.encodeKey);
            ::LeaveCriticalSection(&m_sendCs);
            return true;
        }

    case KZ_MSG_ERROR_TO_CLIENT:
        {
            if (len >= sizeof(KzMsgErrorToClient))
            {
                const KzMsgErrorToClient* pErr = reinterpret_cast<const KzMsgErrorToClient*>(data);
                m_serverErrorText = FormatServerErrorReason(pErr->eReason);
                if (pErr->nTimeForbid > 0)
                {
                    CString extra;
                    extra.Format(_T("（封禁 %d 秒）"), pErr->nTimeForbid);
                    m_serverErrorText += extra;
                }
            }
            else
            {
                m_serverErrorText = _T("服务器返回断开错误通知");
            }
            m_disconnectedByServer = true;
            outErrMsg = m_serverErrorText;
            return false;
        }

    case KZ_MSG_OUT:
        {
            if (len > sizeof(KzMsgHeader))
            {
                size_t maxChars = len - sizeof(KzMsgHeader);
                const char* pText = data + sizeof(KzMsgHeader);
                size_t actualLen = 0;
                while (actualLen < maxChars && pText[actualLen] != '\0')
                {
                    ++actualLen;
                }
                if (actualLen > 0)
                {
                    m_outputQueue.push_back(std::string(pText, actualLen));
                }
            }
            return true;
        }

    case KZ_MSG_CMD:
        {
            if (len > 8)
            {
                UINT cmdId = 0;
                memcpy(&cmdId, data + 4, sizeof(UINT));
                const char* pChat = data + 8;
                size_t maxChars = len - 8;
                size_t actualLen = 0;
                while (actualLen < maxChars && pChat[actualLen] != '\0')
                {
                    ++actualLen;
                }
                std::string cmdText(pChat, actualLen);
                if (m_pLogCallback != NULL && IsPacketCaptureEnabled())
                {
                    std::string preview = (cmdText.size() > 180) ? (cmdText.substr(0, 180) + "...") : cmdText;
                    m_pLogCallback->OnProtocolPacket(cmdId, GbkToWide(preview));
                }
                std::string payload;
                if (ExtractOutputPayload(cmdText, payload))
                {
                    m_outputQueue.push_back(payload);
                }
            }
            return true;
        }

    default:
        // 其他游戏世界消息（场景对象同步、NPC、地图数据等）在保持在线时直接忽略即可
        return true;
    }
}

bool KzProtocolClient::PollAndDispatch(int waitMs, CString& outErrMsg)
{
    if (m_sock == INVALID_SOCKET)
    {
        outErrMsg = _T("网络连接已关闭");
        return false;
    }

    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(m_sock, &rfds);

    timeval tv;
    tv.tv_sec  = waitMs / 1000;
    tv.tv_usec = (waitMs % 1000) * 1000;

    int sel = ::select(0, &rfds, NULL, NULL, &tv);
    if (sel == SOCKET_ERROR)
    {
        outErrMsg.Format(_T("网络读取 select 异常 (WSA=%d)"), ::WSAGetLastError());
        return false;
    }

    if (sel > 0 && FD_ISSET(m_sock, &rfds))
    {
        char tmp[16384];
        while (true)
        {
            int n = ::recv(m_sock, tmp, sizeof(tmp), 0);
            if (n > 0)
            {
                m_recvBuf.insert(m_recvBuf.end(), tmp, tmp + n);
            }
            else if (n == 0)
            {
                outErrMsg = m_serverErrorText.IsEmpty() ? _T("服务器主动关闭了连接") : m_serverErrorText;
                return false;
            }
            else
            {
                int err = ::WSAGetLastError();
                if (err == WSAEWOULDBLOCK)
                {
                    break;
                }
                outErrMsg.Format(_T("接收数据失败 (WSA=%d)"), err);
                return false;
            }
        }
    }

    // 拆包：与 D:\Frame\Module\net\cSend.cpp::OnReceiveSend 完全一致
    size_t consumed = 0;
    while (m_recvBuf.size() - consumed >= sizeof(DWORD))
    {
        DWORD outerLen = 0;
        memcpy(&outerLen, &m_recvBuf[consumed], sizeof(DWORD));

        if (outerLen == 0 || outerLen > 4 * 1024 * 1024)
        {
            outErrMsg.Format(_T("协议包长度异常: %u"), outerLen);
            return false;
        }

        if (m_recvBuf.size() - consumed < sizeof(DWORD) + outerLen)
        {
            break;
        }

        const char* pBuf = &m_recvBuf[consumed + sizeof(DWORD)];
        DWORD nLen = outerLen;
        consumed += sizeof(DWORD) + outerLen;

        std::vector<char> unpackedBuf;
        if (m_recvPackLarge && nLen >= sizeof(DWORD))
        {
            DWORD flag = 0;
            memcpy(&flag, pBuf, sizeof(DWORD));
            if (flag == KZ_PACK_FLAG)
            {
                uLongf destLen = (nLen * 6 > 65536) ? (nLen * 6) : 65536;
                int zRet = Z_BUF_ERROR;
                while (zRet == Z_BUF_ERROR && destLen <= 8 * 1024 * 1024)
                {
                    unpackedBuf.resize(destLen);
                    uLongf outLen = destLen;
                    zRet = uncompress(
                        reinterpret_cast<Bytef*>(&unpackedBuf[0]),
                        &outLen,
                        reinterpret_cast<const Bytef*>(pBuf + 4),
                        nLen - 4);
                    if (zRet == Z_OK)
                    {
                        unpackedBuf.resize(outLen);
                        break;
                    }
                    destLen *= 2;
                }
                if (zRet != Z_OK)
                {
                    outErrMsg.Format(_T("zlib 解压服务端数据包失败 (err=%d)"), zRet);
                    return false;
                }
                pBuf = unpackedBuf.empty() ? NULL : &unpackedBuf[0];
                nLen = static_cast<DWORD>(unpackedBuf.size());
            }
        }

        if (!m_recvGroup)
        {
            if (!HandleInnerMsg(pBuf, nLen, outErrMsg))
            {
                return false;
            }
        }
        else
        {
            DWORD offset = 0;
            while (offset < nLen)
            {
                if (nLen - offset < sizeof(DWORD))
                {
                    outErrMsg = _T("解组包长度截断异常");
                    return false;
                }
                DWORD innerLen = 0;
                memcpy(&innerLen, pBuf + offset, sizeof(DWORD));
                offset += sizeof(DWORD);
                if (innerLen > nLen - offset)
                {
                    outErrMsg = _T("解组内包越界异常");
                    return false;
                }
                if (!HandleInnerMsg(pBuf + offset, innerLen, outErrMsg))
                {
                    return false;
                }
                offset += innerLen;
            }
        }
    }

    if (consumed > 0)
    {
        m_recvBuf.erase(m_recvBuf.begin(), m_recvBuf.begin() + consumed);
    }

    return true;
}

bool KzProtocolClient::WaitForFuncOutput(
    const std::string& expectedFuncPrefix,
    bool ignoreSending,
    int timeoutMs,
    volatile LONG* pGlobalCancel,
    volatile LONG* pLocalCancel,
    std::string& outLineGbk,
    CString& outErrMsg)
{
    DWORD startTick = ::GetTickCount();
    while (true)
    {
        // 先检查已收队列
        while (!m_outputQueue.empty())
        {
            std::string payload = m_outputQueue.front();
            m_outputQueue.pop_front();

            std::string rest;
            std::string funcName = GetFirstToken(payload, rest);
            if (funcName == expectedFuncPrefix)
            {
                if (ignoreSending)
                {
                    std::string rest2;
                    std::string statusTok = GetFirstToken(rest, rest2);
                    if (statusTok == "Sending...")
                    {
                        continue;
                    }
                }
                outLineGbk = payload;
                return true;
            }
        }

        if (IsCancelled(pGlobalCancel, pLocalCancel))
        {
            outErrMsg = _T("用户取消");
            return false;
        }

        if (static_cast<int>(::GetTickCount() - startTick) >= timeoutMs)
        {
            outErrMsg.Format(_T("等待服务端响应 %s 超时 (%d ms)"),
                static_cast<LPCTSTR>(GbkToWide(expectedFuncPrefix)), timeoutMs);
            return false;
        }

        if (!PollAndDispatch(80, outErrMsg))
        {
            return false;
        }
    }
}

bool KzProtocolClient::ConnectAndHandshake(
    const CString& gameIp,
    int gamePort,
    int timeoutMs,
    volatile LONG* pGlobalCancel,
    volatile LONG* pLocalCancel,
    CString& outErrMsg)
{
    m_sendEncode    = true;
    m_recvGroup     = true;
    m_recvPackLarge = true;
    m_handshakeDone = false;

    if (!ConnectTcp(gameIp, gamePort, timeoutMs, pGlobalCancel, pLocalCancel, outErrMsg))
    {
        return false;
    }

    // 初始化默认握手密钥（与 cNetMsg::InitEncode 完全一致）
    m_encrypt.MakeKey(CEncrypt::Encrypt_AES_CFB, KZ_INIT_ENCODE_KEY);

    KzMsgQueryEncodeLogin req;
    ZeroMemory(&req, sizeof(req));
    req.wType = KZ_MSG_QUERY_ENCODE_LOGIN;
    req.wID   = 0;

    if (!SendFramedMsg(&req, sizeof(req), true))
    {
        outErrMsg = _T("发送密钥握手请求失败");
        Close();
        return false;
    }

    DWORD startTick = ::GetTickCount();
    while (!m_handshakeDone)
    {
        if (IsCancelled(pGlobalCancel, pLocalCancel))
        {
            outErrMsg = _T("用户取消");
            Close();
            return false;
        }
        if (static_cast<int>(::GetTickCount() - startTick) >= timeoutMs)
        {
            outErrMsg.Format(_T("等待服务器密钥握手超时 (%d ms)"), timeoutMs);
            Close();
            return false;
        }
        if (!PollAndDispatch(80, outErrMsg))
        {
            Close();
            return false;
        }
    }

    return true;
}

bool KzProtocolClient::QueryId(
    int timeoutMs,
    volatile LONG* pGlobalCancel,
    volatile LONG* pLocalCancel,
    int& outLinkId,
    CString& outErrMsg)
{
    outLinkId = 0;
    if (!SendCmd(KZ_CMD_LOGIN, "QueryIDServer()"))
    {
        outErrMsg = _T("发送 QueryIDServer 命令失败");
        return false;
    }

    std::string reply;
    if (!WaitForFuncOutput("func_QueryIDServer", false, timeoutMs, pGlobalCancel, pLocalCancel, reply, outErrMsg))
    {
        return false;
    }

    std::istringstream iss(reply);
    std::string func, ok;
    int linkId = 0;
    iss >> func >> ok >> linkId;
    if (ok != "OK")
    {
        outErrMsg = _T("QueryIDServer 失败: ") + GbkToWide(reply);
        return false;
    }

    m_linkId = linkId;
    outLinkId = linkId;
    return true;
}

bool KzProtocolClient::LoginAccount(
    const CString& account,
    const CString& password,
    const CString& plate,
    int timeoutMs,
    volatile LONG* pGlobalCancel,
    volatile LONG* pLocalCancel,
    CString& outErrMsg)
{
    std::string accGbk   = EscapeLuaSingleQuote(WideToGbk(account));
    std::string pwdGbk   = EscapeLuaSingleQuote(WideToGbk(password));
    std::string plateGbk = EscapeLuaSingleQuote(WideToGbk(plate.IsEmpty() ? _T("官方") : plate));
    std::string localIp  = GetLocalIpString();
    std::string mac      = "00:00:00:00:00:00";
    std::string pcInfo   = "KzBatchLogin";

    // 与 D:\Frame\Run\script\kjclient\Net.lua:16 与 Db1\Cmd_Login.cpp:154 完全一致
    std::ostringstream oss;
    oss << "Login('" << accGbk << "','" << pwdGbk << "','" << localIp
        << "','" << plateGbk << "','" << mac << "','" << pcInfo << "')";

    if (!SendCmd(KZ_CMD_LOGIN, oss.str()))
    {
        outErrMsg = _T("发送账号登录命令失败");
        return false;
    }

    std::string reply;
    if (!WaitForFuncOutput("func_LoginGame", true, timeoutMs, pGlobalCancel, pLocalCancel, reply, outErrMsg))
    {
        return false;
    }

    std::string rest, statusTok, rest2;
    GetFirstToken(reply, rest);
    statusTok = GetFirstToken(rest, rest2);

    if (statusTok != "OK")
    {
        outErrMsg = statusTok.empty() ? _T("账号登录失败") : GbkToWide(statusTok);
        return false;
    }

    return true;
}

bool KzProtocolClient::QueryAccountChars(
    int timeoutMs,
    volatile LONG* pGlobalCancel,
    volatile LONG* pLocalCancel,
    std::vector<CString>& outRoleNames,
    CString& outErrMsg)
{
    outRoleNames.clear();
    if (!SendCmd(KZ_CMD_SELECT, "QueryAccountChar()"))
    {
        outErrMsg = _T("发送查询角色列表命令失败");
        return false;
    }

    std::string reply;
    if (!WaitForFuncOutput("func_QueryAccountChar", true, timeoutMs, pGlobalCancel, pLocalCancel, reply, outErrMsg))
    {
        return false;
    }

    std::string rest, statusTok, charsPart;
    GetFirstToken(reply, rest);
    statusTok = GetFirstToken(rest, charsPart);
    if (statusTok != "OK")
    {
        outErrMsg = statusTok.empty() ? _T("查询角色列表失败") : GbkToWide(statusTok);
        return false;
    }

    // 角色列表通常以逗号或空格分隔
    for (size_t i = 0; i < charsPart.size(); ++i)
    {
        if (charsPart[i] == ',')
        {
            charsPart[i] = ' ';
        }
    }
    std::istringstream iss(charsPart);
    std::string name;
    while (iss >> name)
    {
        outRoleNames.push_back(GbkToWide(name));
    }

    return true;
}

bool KzProtocolClient::SelectRole(
    const CString& roleName,
    const CString& clientVersion,
    int timeoutMs,
    volatile LONG* pGlobalCancel,
    volatile LONG* pLocalCancel,
    CString& outErrMsg)
{
    std::string roleGbk = EscapeLuaSingleQuote(WideToGbk(roleName));
    std::string verGbk  = EscapeLuaSingleQuote(WideToGbk(clientVersion));

    // 与 Db1\Cmd_Select.cpp:522 完全一致；当 verGbk 为空 "" 时服务端跳过版本比对
    std::ostringstream oss;
    oss << "SelectChar('" << roleGbk << "','" << verGbk << "')";

    if (!SendCmd(KZ_CMD_SELECT, oss.str()))
    {
        outErrMsg = _T("发送选角命令失败");
        return false;
    }

    std::string reply;
    if (!WaitForFuncOutput("func_SelectChar", true, timeoutMs, pGlobalCancel, pLocalCancel, reply, outErrMsg))
    {
        return false;
    }

    std::string rest, statusTok, rest2;
    GetFirstToken(reply, rest);
    statusTok = GetFirstToken(rest, rest2);

    if (statusTok != "OK")
    {
        if (statusTok == "Error")
        {
            std::string detailRest;
            std::string detailTok = GetFirstToken(rest2, detailRest);
            outErrMsg = detailTok.empty() ? _T("选择角色失败") : GbkToWide(detailTok);
        }
        else if (statusTok == "False" || statusTok.empty())
        {
            outErrMsg = _T("选择角色失败");
        }
        else
        {
            outErrMsg = GbkToWide(statusTok);
        }
        return false;
    }

    return true;
}

bool KzProtocolClient::EnterGame(
    int timeoutMs,
    volatile LONG* pGlobalCancel,
    volatile LONG* pLocalCancel,
    CString& outErrMsg)
{
    if (!SendCmd(KZ_CMD_ENTER, "EnterGame()"))
    {
        outErrMsg = _T("发送进入游戏命令失败");
        return false;
    }

    std::string reply;
    if (!WaitForFuncOutput("func_EnterGame", false, timeoutMs, pGlobalCancel, pLocalCancel, reply, outErrMsg))
    {
        return false;
    }

    std::string rest, statusTok, rest2;
    GetFirstToken(reply, rest);
    statusTok = GetFirstToken(rest, rest2);

    if (statusTok != "OK")
    {
        if (statusTok == "Error")
        {
            std::string detailRest;
            std::string detailTok = GetFirstToken(rest2, detailRest);
            outErrMsg = detailTok.empty() ? _T("进入游戏失败") : GbkToWide(detailTok);
        }
        else if (statusTok.empty())
        {
            outErrMsg = _T("进入游戏失败");
        }
        else
        {
            outErrMsg = GbkToWide(statusTok);
        }
        return false;
    }

    return true;
}

bool KzProtocolClient::KeepOnlineLoop(
    volatile LONG* pGlobalCancel,
    volatile LONG* pLocalCancel,
    CString& outDisconnectReason)
{
    DWORD lastPingTick = ::GetTickCount();
    while (!IsCancelled(pGlobalCancel, pLocalCancel))
    {
        DWORD now = ::GetTickCount();
        if (now - lastPingTick >= 5000)
        {
            if (!SendPing())
            {
                outDisconnectReason = _T("发送心跳包失败，连接中断");
                return false;
            }
            lastPingTick = now;
        }

        CString errMsg;
        if (!PollAndDispatch(120, errMsg))
        {
            outDisconnectReason = errMsg;
            return false;
        }

        // 清空在线期间无需处理的 Output 文本，防止队列积压
        if (m_outputQueue.size() > 64)
        {
            m_outputQueue.clear();
        }
    }

    outDisconnectReason = _T("已手动下线");
    return true;
}

bool KzProtocolClient::QueryGameServers(
    const CString& selectIp,
    int selectPort,
    int timeoutMs,
    std::vector<KzServerEntry>& outServers,
    CString& outErrMsg)
{
    outServers.clear();

    KzProtocolClient client;
    client.m_sendEncode    = false; // ServerSelect 不加密客户端上行 (cClientSelect.h)
    client.m_recvGroup     = true;
    client.m_recvPackLarge = true;

    if (!client.ConnectTcp(selectIp, selectPort, timeoutMs, NULL, NULL, outErrMsg))
    {
        return false;
    }

    // 与 cClient::OnConnect:245 一致：非加密连接先发 MsgIdle
    KzMsgIdle idle;
    ZeroMemory(&idle, sizeof(idle));
    idle.wType = KZ_MSG_IDLE;
    idle.wID   = 0;
    if (!client.SendFramedMsg(&idle, sizeof(idle), false))
    {
        outErrMsg = _T("向选服服务器发送握手包失败");
        return false;
    }

    ::Sleep(150);

    if (!client.SendCmd(KZ_CMD_SEL_SECTION, "QueryGame()"))
    {
        outErrMsg = _T("向选服服务器发送 QueryGame() 失败");
        return false;
    }

    std::string reply;
    if (!client.WaitForFuncOutput("func_QueryGame", false, timeoutMs, NULL, NULL, reply, outErrMsg))
    {
        return false;
    }

    // 解析 func_QueryGame 输出：每条记录形如
    // Game_抗战超前体验服务器 Game_抗战超前体验服务器 IP=192.168.101.105,game_port=10002,game_flag=...,Version=...
    // 或单行空格/换行分隔
    std::istringstream iss(reply);
    std::string line;
    bool firstLine = true;
    while (std::getline(iss, line))
    {
        if (firstLine)
        {
            firstLine = false;
            size_t pos = line.find("func_QueryGame");
            if (pos != std::string::npos)
            {
                line = line.substr(pos + strlen("func_QueryGame"));
            }
        }

        // 去掉回车与首尾空格
        while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == ' ' || line[line.size() - 1] == '\t'))
        {
            line.erase(line.size() - 1);
        }
        size_t firstNonSpace = line.find_first_not_of(" \t");
        if (firstNonSpace == std::string::npos)
        {
            continue;
        }
        line = line.substr(firstNonSpace);

        // 收集所有 key=value
        std::istringstream ls(line);
        std::string serverKey;
        ls >> serverKey;
        if (serverKey.size() < 5 || _strnicmp(serverKey.c_str(), "Game_", 5) != 0)
        {
            continue;
        }
        if (_strnicmp(serverKey.c_str(), "Game_login", 10) == 0)
        {
            continue;
        }

        KzServerEntry entry;
        entry.rawKey = GbkToWide(serverKey);
        entry.name   = GbkToWide(serverKey.substr(5));

        std::string restLine;
        std::getline(ls, restLine);
        for (size_t i = 0; i < restLine.size(); ++i)
        {
            if (restLine[i] == ',')
            {
                restLine[i] = ' ';
            }
        }

        std::istringstream kvs(restLine);
        std::string token;
        while (kvs >> token)
        {
            size_t eq = token.find('=');
            if (eq == std::string::npos)
            {
                continue;
            }
            std::string k = token.substr(0, eq);
            std::string v = token.substr(eq + 1);
            if (k == "IP")
            {
                entry.ip = GbkToWide(v);
            }
            else if (k == "game_port")
            {
                entry.gamePort = atoi(v.c_str());
            }
            else if (k == "game_flag")
            {
                entry.gameFlag = atol(v.c_str());
            }
            else if (k == "Version")
            {
                entry.version = GbkToWide(v);
            }
            else if (k == "game")
            {
                entry.onlineInfo = GbkToWide(v);
            }
        }

        if (!entry.ip.IsEmpty() && entry.gamePort > 0)
        {
            outServers.push_back(entry);
        }
    }

    if (outServers.empty())
    {
        outErrMsg = _T("已连接选服服务器，但未解析到可用游戏区服（原始返回: ") + GbkToWide(reply.substr(0, 120)) + _T("）");
        return false;
    }

    return true;
}
