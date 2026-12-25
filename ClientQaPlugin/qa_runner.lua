-- ============================================================================
-- 内网 QA 插件式剧本总入口 (ClientQaPlugin\qa_runner.lua)
-- 文件编码：GBK (CP936) + CRLF
--
-- 插件扩展说明（以后新增功能无需修改 C++ 客户端，也无需修改本文件！）：
--   直接在 ClientQaPlugin\ 目录（或 ClientQaPlugin\modules\ 子目录）新建任意 .lua 文件，
--   例如 qa_answer.lua、qa_ask.lua，在里面往 QA_SCENARIOS 注册自己的函数即可：
--
--     QA_SCENARIOS["qa_answer"] = function()
--         QA_Log("执行答题模块...")
--         QA_Wait(2)
--     end
--
--   客户端会在每次启动剧本时自动扫描加载同目录及 modules\ 下全部 .lua（支持明文和 KZLE 加密）！
-- ============================================================================

g_QA = g_QA or {
    running    = false,
    scenario   = "",
    param1     = "",
    param2     = "",
    waitUntil  = 0
}

-- 全局剧本插件注册表：所有扩展 .lua 模块直接往此表挂接处理函数
QA_SCENARIOS = {}

-- 公共场景坐标配置表（可按内网实际坐标随时修改）
QA_SCENE_CONFIG = {
    hangmu_idle       = { map = "航母",     x = 120, y = 120, desc = "航母挂机" },
    nansha_idle       = { map = "南沙群岛", x = 120, y = 120, desc = "南沙挂机" },
    jidi_idle         = { map = "基地",     x = 120, y = 120, desc = "基地打小动物测试" },
    boss_nanjing      = { map = "南京",     x = 150, y = 150, desc = "南京BOSS测试" },
    boss_tianjin      = { map = "天津",     x = 150, y = 150, desc = "天津BOSS测试" },
    boss_shenyang     = { map = "沈阳",     x = 150, y = 150, desc = "沈阳BOSS测试" },
    boss_hukang       = { map = "胡康",     x = 150, y = 150, desc = "胡康BOSS测试" },
    hangmu_zhongjiang = { map = "航母",     x = 140, y = 140, npc = "中将", desc = "航母找中将测试" }
}

-- ============================================================================
-- 全局公共工具函数（供同目录所有扩展模块直接调用）
-- ============================================================================
function QA_Log(msg)
    local player = GetMainPlayer()
    local roleName = (player ~= nil and player.GetName ~= nil) and player:GetName() or "Unknown"
    local text = string.format("[QA:%s] %s", tostring(roleName), tostring(msg))
    if print ~= nil then
        print(text)
    end
    local logFile = (g_QA_LogPath ~= nil and g_QA_LogPath ~= "") and g_QA_LogPath or "qa_runner.log"
    local f = io.open(logFile, "a")
    if f ~= nil then
        f:write(os.date("%H:%M:%S ") .. text .. "\n")
        f:close()
    end
end

function QA_GetMapName()
    local map = GetActiveMap()
    if map ~= nil then
        return map:GetMapName()
    end
    return ""
end

function QA_GetPos()
    local player = GetMainPlayer()
    if player ~= nil then
        return player:GetX(), player:GetY()
    end
    return 0, 0
end

function QA_Distance(x1, y1, x2, y2)
    local dx = x1 - x2
    local dy = y1 - y2
    return math.sqrt(dx * dx + dy * dy)
end

function QA_Wait(seconds)
    g_QA.waitUntil = os.time() + (seconds or 1)
end

function QA_Stop(reason)
    g_QA.running = false
    if reason ~= nil and reason ~= "" then
        QA_Log(reason)
    end
end

function QA_LongMoveTo(tx, ty)
    local mainChar = GetMainChar()
    if mainChar == nil then
        return false
    end
    mainChar:ClearMsg()
    mainChar:ClearMoveList()
    mainChar:LongMove(tx, ty)
    return true
end

function QA_InteractNpcByName(npcName)
    local map = GetActiveMap()
    if map == nil then
        return false
    end
    local npc = map:FindNpc(npcName)
    if npc == nil then
        return false
    end
    Interaction(npc)
    return true
end

-- ============================================================================
-- 内置基础场景逻辑（挂接到 QA_SCENARIOS，也可被同名扩展模块覆盖）
-- ============================================================================
local function Step_GenericScene(cfg)
    local mapName = QA_GetMapName()
    local x, y = QA_GetPos()

    if cfg.map ~= nil and cfg.map ~= "" and mapName ~= cfg.map then
        QA_Log("[" .. cfg.desc .. "] 当前在【" .. mapName .. "】，目标地图【" .. cfg.map .. "】；请补充跨图传送逻辑")
        QA_Wait(5)
        return
    end

    if cfg.npc ~= nil and cfg.npc ~= "" then
        local map = GetActiveMap()
        local npc = (map ~= nil) and map:FindNpc(cfg.npc) or nil
        if npc ~= nil then
            local nx, ny = npc:GetX(), npc:GetY()
            if QA_Distance(x, y, nx, ny) <= 6 then
                QA_Log("[" .. cfg.desc .. "] 已抵达 NPC【" .. cfg.npc .. "】旁，触发交互")
                Interaction(npc)
                QA_Wait(4)
                return
            else
                QA_LongMoveTo(nx, ny)
                QA_Wait(2)
                return
            end
        end
    end

    if QA_Distance(x, y, cfg.x, cfg.y) > 4 then
        QA_Log("[" .. cfg.desc .. "] 寻路前往 (" .. cfg.x .. "," .. cfg.y .. ")")
        QA_LongMoveTo(cfg.x, cfg.y)
        QA_Wait(2)
    else
        QA_Log("[" .. cfg.desc .. "] 已就位于目标点 (" .. x .. "," .. y .. ")")
        QA_Wait(5)
    end
end

QA_SCENARIOS["beiping_to_nansha"] = function()
    local mapName = QA_GetMapName()
    local x, y = QA_GetPos()

    if mapName == "南沙群岛" then
        QA_Stop("已抵达目标地图【南沙群岛】(" .. x .. "," .. y .. ")")
        return
    end

    if mapName == "北平" then
        local npcName = "车夫"
        local targetX, targetY = 120, 120
        local map = GetActiveMap()
        local npc = (map ~= nil) and map:FindNpc(npcName) or nil
        if npc ~= nil then
            local nx, ny = npc:GetX(), npc:GetY()
            if QA_Distance(x, y, nx, ny) <= 6 then
                QA_Log("已到达北平【" .. npcName .. "】旁，触发对话")
                Interaction(npc)
                QA_Wait(3)
            else
                QA_LongMoveTo(nx, ny)
                QA_Wait(2)
            end
        else
            QA_LongMoveTo(targetX, targetY)
            QA_Wait(2)
        end
        return
    end

    QA_Log("当前位于【" .. mapName .. "】(" .. x .. "," .. y .. ")，等待中转到南沙群岛")
    QA_Wait(3)
end

QA_SCENARIOS["huoyan_task"] = function()
    local player = GetMainPlayer()
    if player == nil then
        return
    end
    local taskName = "火眼金睛"
    local npcName  = "情报员"
    local targetX, targetY = 150, 150

    if player:IsFinishedTask(taskName) >= 1 then
        QA_Stop("任务【" .. taskName .. "】已完成")
        return
    end

    local x, y = QA_GetPos()
    if player:HaveTask(taskName) < 1 then
        local map = GetActiveMap()
        local npc = (map ~= nil) and map:FindNpc(npcName) or nil
        if npc ~= nil then
            local nx, ny = npc:GetX(), npc:GetY()
            if QA_Distance(x, y, nx, ny) <= 6 then
                QA_Log("已到达火眼任务NPC【" .. npcName .. "】旁，触发对话")
                Interaction(npc)
                QA_Wait(3)
            else
                QA_LongMoveTo(nx, ny)
                QA_Wait(2)
            end
        else
            QA_LongMoveTo(targetX, targetY)
            QA_Wait(2)
        end
        return
    end

    QA_Log("已持有任务【" .. taskName .. "】，当前地图【" .. QA_GetMapName() .. "】(" .. x .. "," .. y .. ")")
    QA_Wait(4)
end

QA_SCENARIOS["move"] = function()
    local tx = tonumber(g_QA.param1) or 0
    local ty = tonumber(g_QA.param2) or 0
    local x, y = QA_GetPos()
    if QA_Distance(x, y, tx, ty) <= 3 then
        QA_Stop("自动寻路已抵达目标点 (" .. tx .. "," .. ty .. ")")
        return
    end
    QA_LongMoveTo(tx, ty)
    QA_Wait(2)
end

QA_SCENARIOS["talk"] = function()
    if QA_InteractNpcByName(g_QA.param1) then
        QA_Stop("已触发与 NPC【" .. g_QA.param1 .. "】的对话")
    else
        QA_Log("附近未找到 NPC【" .. g_QA.param1 .. "】，等待重试...")
        QA_Wait(2)
    end
end

-- ============================================================================
-- 外部指令入口与定时驱动
-- ============================================================================
function QA_OnExternalCommand(rawCmd)
    if rawCmd == nil or rawCmd == "" then
        return
    end

    if rawCmd == "STOP" then
        g_QA.running = false
        g_QA.scenario = ""
        QA_Log("收到停止指令，已停止当前剧本")
        return
    end

    local body = rawCmd
    if string.sub(rawCmd, 1, 6) == "START|" then
        body = string.sub(rawCmd, 7)
    end

    if body == "info" then
        local x, y = QA_GetPos()
        QA_Log("状态汇报 => 地图=【" .. QA_GetMapName() .. "】, 坐标=(" .. x .. "," .. y .. ")")
        return
    end

    local _, _, mx, my = string.find(body, "^move:(%d+),(%d+)$")
    if mx ~= nil and my ~= nil then
        g_QA.running   = true
        g_QA.scenario  = "move"
        g_QA.param1    = mx
        g_QA.param2    = my
        g_QA.waitUntil = 0
        QA_Log("启动单图寻路 => (" .. mx .. "," .. my .. ")")
        QA_LongMoveTo(tonumber(mx), tonumber(my))
        return
    end

    local _, _, npcName = string.find(body, "^talk:(.+)$")
    if npcName ~= nil then
        g_QA.running   = true
        g_QA.scenario  = "talk"
        g_QA.param1    = npcName
        g_QA.waitUntil = 0
        QA_Log("启动对话NPC => " .. npcName)
        return
    end

    g_QA.running   = true
    g_QA.scenario  = body
    g_QA.waitUntil = 0
    QA_Log("切换角色流程场景 => " .. body)
end

function QA_Tick()
    if not g_QA.running then
        return
    end
    if g_QA.waitUntil > 0 and os.time() < g_QA.waitUntil then
        return
    end

    local fn = QA_SCENARIOS[g_QA.scenario]
    if fn ~= nil then
        fn()
    elseif QA_SCENE_CONFIG[g_QA.scenario] ~= nil then
        Step_GenericScene(QA_SCENE_CONFIG[g_QA.scenario])
    else
        QA_Stop("未知场景名：" .. tostring(g_QA.scenario) .. "，自动停止")
    end
end