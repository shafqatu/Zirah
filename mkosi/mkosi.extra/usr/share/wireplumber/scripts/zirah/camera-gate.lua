-- Zirah: the camera's second door (docs/design.md "Zirah Camera").
--
-- Every camera stream an app makes through PipeWire is linked to its camera
-- by this policy's linking hooks. This hook stands before the link is made:
-- a stream from a program that hasn't been allowed waits, unlinked, while the
-- shell asks the person (the card top right). The question and the answer
-- travel through the "zirah-camera" metadata object, which this script makes:
--
--   ask.<stream node id>    this script: {"who","app","pid","node"} (JSON)
--   answer.<stream node id> the shell: "allow" or "deny" (this time)
--   rule.<program>          the shell: "allow" (Always allow) or "deny"
--   level                   the shell: "standard" or "strict" (Security Center)
--
-- Standard: Zirah's own camera parts (zirah-*) don't ask; others ask once
-- and their "Always allow" is kept. Strict: everything asks every time.
--
-- Strict is not something a client can claim: only the system-started
-- WirePlumber of zirah-wireplumber@.service runs with ZIRAH_CAMERA_STRICT=1
-- (its environment is fixed there; src/securityd/camerastrict.h). Then, for
-- every client but WirePlumber itself (primary group zirah-camera, which only
-- the Strict services have) and root (the security service, which relays the
-- card's answers):
--   - the node factories (spa-node-factory, spa-device-factory, adapter) and
--     link-factory are hidden (PipeWire lets a client use any factory it can
--     see), so no client can have PipeWire open a camera for it or link itself
--     to one;
--   - the "zirah-camera" metadata can be read but not written, so a program
--     can't answer its own question; the shell's answers come through the
--     security service (D-Bus, the same polkit check as the firewall's).
-- Store apps through the portal ask every time at Strict too, unless the
-- portal's own question was answered a moment ago (not asked twice).
-- Apps from Zirah Store come through the camera portal, which asks with
-- Zirah's card and keeps the answer (access-portal.lua hides the cameras
-- until then), so they aren't asked again here. Without the shell (nobody
-- answers), streams just wait.

lutils = require ("linking-utils")
log = Log.open_topic ("s-linking")

local meta = ImplMetadata ("zirah-camera")
meta:activate (Features.ALL, function (m, e)
  if e then log:warning ("zirah-camera metadata: " .. tostring (e)) end
end)

local clients_om = ObjectManager { Interest { type = "client" } }
clients_om:activate ()
local streams_om = ObjectManager { Interest { type = "node", Constraint { "media.class", "=", "Stream/Input/Video" } } }
streams_om:activate ()

local strict = os.getenv ("ZIRAH_CAMERA_STRICT") == "1"
local cameraGid = tonumber (os.getenv ("ZIRAH_CAMERA_GID") or "")
local portalAsked = {}  -- app id → when the camera portal's question was answered (seconds)

local asked = {}     -- stream node id → true while its question is open
local answers = {}   -- stream node id → "allow" | "deny" (for the stream's life)
local serialOf = {}  -- stream node id → its object.serial (PipeWire reuses ids, never serials)

local function value (key)
  local v = meta:find (0, key)
  return v
end

local function trusted (cprops)
  if cprops == nil then return false end
  if cprops ["pipewire.sec.uid"] == "0" then return true end
  return cameraGid ~= nil and tonumber (cprops ["pipewire.sec.gid"] or "") == cameraGid
end

local function rescan ()
  local source = Plugin.find ("standard-event-source")
  if source then source:call ("schedule-rescan", "linking") end
end

meta:connect ("changed", function (m, subject, key, t, v)
  if subject ~= 0 or key == nil then return end
  local id = key:match ("^answer%.(%d+)$")
  if id then
    if v == nil then return end
    answers [tonumber (id)] = v
    asked [tonumber (id)] = nil
    m:set (0, "ask." .. id, nil, nil)
    m:set (0, key, nil, nil)
    rescan ()
  elseif key:match ("^rule%.") or key == "level" then
    rescan ()
  end
end)

-- A stream that went away takes its question along
streams_om:connect ("object-removed", function (om, node)
  local ok, props = pcall (function () return node.properties end)
  local id = (ok and props and tonumber (props ["object.id"] or "")) or node ["bound-id"]
  if id == nil then return end
  if asked [id] then meta:set (0, "ask." .. id, nil, nil) end
  asked [id] = nil
  answers [id] = nil
  serialOf [id] = nil
end)

-- The camera portal's question, answered a moment ago (not asked twice)
local pps = Plugin.find ("portal-permissionstore")
if pps then
  pps:connect ("changed", function (p, table, id, deleted, permissions)
    if table == "devices" and id == "camera" and permissions then
      for app, _ in pairs (permissions) do portalAsked [app] = os.time () end
    end
  end)
end

SimpleEventHook {
  name = "linking/zirah-camera-gate",
  after = "linking/find-best-target",
  before = "linking/prepare-link",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "select-target" },
    },
  },
  execute = function (event)
    local source, om, si, si_props, si_flags, target = lutils:unwrap_select_target_event (event)
    if not target then return end
    local tp = target.properties
    if tp ["media.class"] ~= "Video/Source" then return end
    -- Only cameras: a device's node. A picture an app makes (the screen-sharing
    -- portal's stream, a virtual camera) isn't a camera; as the top bar's light
    -- (src/shell/status.cpp) counts them
    if tp ["media.role"] == "Screen" then return end
    if tp ["device.id"] == nil and (tp ["application.name"] ~= nil or tp ["application.process.binary"] ~= nil) then return end
    if si_props ["media.class"] ~= "Stream/Input/Video" then return end

    local node = si:get_associated_proxy ("node")
    local id = node ["bound-id"]
    -- A new stream that got a gone stream's id: nothing of the old one applies
    local serial = node.properties ["object.serial"] or ""
    if serialOf [id] ~= serial then
      asked [id] = nil
      answers [id] = nil
      serialOf [id] = serial
    end
    local client = clients_om:lookup {
      Constraint { "bound-id", "=", tonumber (node.properties ["client.id"]), type = "gobject" }
    }
    local cprops = client and client.properties or {}
    local appId = cprops ["pipewire.access.portal.app_id"]
    local viaPortal = cprops ["pipewire.access"] == "portal" and appId ~= nil
    -- Through the camera portal, which asked with Zirah's card: a Store app
    -- (at Standard always fine, the portal keeps its answer; at Strict only if
    -- it asked a moment ago), or Firefox and other programs right after their
    -- portal question (not asked twice)
    if viaPortal then
      local t = portalAsked [appId]
      local fresh = t ~= nil and os.time () - t < 60
      if appId ~= "" and (not strict or fresh) then return end
      if appId == "" and fresh and answers [id] == nil then answers [id] = "allow" end
    end

    local who = cprops ["application.process.binary"] or si_props ["application.process.binary"]
                or si_props ["application.name"] or "unknown"
    local level = strict and "strict" or (value ("level") or "standard")
    local answer = answers [id]
    if answer == "allow" then return end
    if answer == "deny" then
      event:set_data ("target", nil)
      return
    end
    if level ~= "strict" then
      if who:match ("^zirah%-") then return end
      local rule = value ("rule." .. who)
      if rule == "allow" then return end
      if rule == "deny" then
        event:set_data ("target", nil)
        return
      end
    end

    -- Ask, and keep the stream unlinked until the answer comes
    if not asked [id] then
      asked [id] = true
      local q = Json.Object {
        who = who,
        app = si_props ["application.name"] or cprops ["application.name"] or who,
        pid = cprops ["pipewire.sec.pid"] or cprops ["application.process.id"] or "",
        node = tostring (id),
        camera = target.properties ["node.description"] or target.properties ["node.name"] or "",
        level = level,
      }
      meta:set (0, "ask." .. id, "Spa:String:JSON", q:to_string ())
      log:info (si, "zirah camera gate: asking about " .. who)
    end
    event:stop_processing ()
  end
}:register ()

-- ---- Strict: what untrusted clients may not use ------------------------------------
-- The Strict PipeWire (its own pipewire.conf) gives clients of the ordinary socket
-- "default" access: they hold no permissions until granted. access-default.lua
-- leaves them with none (access.rules in 60-zirah-camera.conf), and this grants
-- them in one update, the locks included, so nothing can act before the locks.
if strict then
  local locked = {
    ["spa-node-factory"] = true, ["spa-device-factory"] = true,
    ["adapter"] = true, ["link-factory"] = true,
  }
  local factories_om = ObjectManager { Interest { type = "factory" } }
  local all_clients = ObjectManager { Interest { type = "client" } }

  local function grant (client)
    local p = client.properties
    local access = p ["pipewire.access"]
    if trusted (p) then
      if access == "default" then client:update_permissions { ["any"] = "all" } end
      return
    end
    local perms = {}
    for f in factories_om:iterate () do
      if locked [f.properties ["factory.name"]] then perms [f ["bound-id"]] = "-" end
    end
    local mid = meta ["bound-id"]
    if mid ~= nil then perms [mid] = "r" end
    if access == "default" then
      perms ["any"] = "all"
    elseif access == "flatpak" or access == "restricted" or p ["pipewire.sec.flatpak"] ~= nil then
      perms ["any"] = "rx"
    end
    client:update_permissions (perms)
  end
  local function grantAll ()
    for c in all_clients:iterate () do grant (c) end
  end

  all_clients:connect ("object-added", function (_, client)
    -- after access-default.lua has had its turn
    Core.idle_add (function () grant (client); return false end)
  end)
  factories_om:connect ("object-added", function () grantAll () end)
  factories_om:activate ()
  all_clients:activate ()
  -- the metadata's id is known once it's exported
  Core.timeout_add (1000, function () grantAll (); return false end)
  log:info ("zirah camera gate: Strict (factories and answers locked for clients)")
end
