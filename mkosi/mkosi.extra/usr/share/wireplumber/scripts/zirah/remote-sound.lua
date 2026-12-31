-- Zirah: Zirah Remote's sound (src/remote/CONTRACT.md "Sound and the microphone").
--
-- While someone works at this Zirah from another computer, the sound helper
-- (zirah-remote-sound, src/remotedesktop/soundhelper.cpp) has a sink of its own
-- ("Sound on <computer>"), and, once they asked for it, a microphone of its own
-- ("Microphone on <computer>"). This hook makes them the defaults while they're
-- there, so a call here hears that person; and while the sink is there, every
-- program's sound goes to it, a program that picked the speakers too (this
-- Zirah's own speakers stay quiet; only a stream that says it may never be
-- moved, node.dont-reconnect, stays where it is).
--
-- Nothing is kept: the person's own pick (default.configured.*, which
-- WirePlumber saves) isn't touched. This only decides "default.audio.sink" and
-- "default.audio.source" while the helper's nodes exist; when they go, the next
-- rescan gives back what the person picked.
--
-- Only the helper's own nodes count: it runs setgid zirah-remote-sound (958, a
-- group with no members and no files, mkosi.postinst.chroot) and connects with
-- it before it drops it, so its client's pipewire.sec.gid (from the socket,
-- SO_PEERCRED, which no program chooses) is 958; another program naming a node
-- "zirah-remote.…" doesn't get the sound. (Not the AppArmor label: Debian 13's
-- kernel doesn't put it on Unix sockets.)

log = Log.open_topic ("s-default-nodes")
lutils = require ("linking-utils")

local GID = 958

local clients_om = ObjectManager { Interest { type = "client" } }
clients_om:activate ()

local function ours (props, class)
  local name = props ["node.name"] or ""
  local want = class == "Audio/Sink" and "^zirah%-remote%.speakers%." or "^zirah%-remote%.microphone%."
  if props ["media.class"] ~= class or not name:match (want) then return false end
  local cid = tonumber (props ["client.id"] or "")
  if cid == nil then return false end
  local client = clients_om:lookup { Constraint { "bound-id", "=", cid, type = "gobject" } }
  if client == nil then return false end
  return tonumber (client.properties ["pipewire.sec.gid"] or "") == GID
end

local function rescan (what)
  local source = Plugin.find ("standard-event-source")
  if source then source:call ("schedule-rescan", what) end
end

SimpleEventHook {
  name = "zirah/remote-sound-default",
  after = { "default-nodes/find-best-default-node",
            "default-nodes/find-selected-default-node",
            "default-nodes/find-stored-default-node" },
  before = "default-nodes/apply-default-node",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "select-default-node" },
    },
  },
  execute = function (event)
    local t = event:get_properties () ["default-node.type"]
    local class = t == "audio.sink" and "Audio/Sink" or t == "audio.source" and "Audio/Source" or nil
    if class == nil then return end
    local available = event:get_data ("available-nodes")
    available = available and available:parse ()
    if not available then return end
    -- (the newest, should two people be working here at once)
    -- (object.serial: PipeWire reuses ids, never serials)
    local best, bestSerial = nil, -1
    for _, props in ipairs (available) do
      local serial = tonumber (props ["object.serial"] or "") or -1
      if ours (props, class) and serial > bestSerial then best, bestSerial = props ["node.name"], serial end
    end
    if best then
      log:info ("Zirah Remote: default " .. t .. " " .. best .. " while it's there")
      event:set_data ("selected-node-priority", 1000000)
      event:set_data ("selected-node", best)
    elseif t == "audio.source" then
      -- Never what the helper's sink plays (its monitor) as the microphone: a
      -- call here would send that person their own sound back
      local selected = event:get_data ("selected-node") or ""
      if selected:match ("^zirah%-remote%.speakers%.") then
        event:set_data ("selected-node-priority", 0)
        event:set_data ("selected-node", nil)
      end
    end
  end
}:register ()

-- Every program's sound to the helper's sink while it's there, before
-- WirePlumber looks at a target a stream or the person picked
SimpleEventHook {
  name = "zirah/remote-sound-target",
  before = "linking/find-defined-target",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "select-target" },
    },
  },
  execute = function (event)
    local source, om, si, si_props, si_flags, target = lutils:unwrap_select_target_event (event)
    if target or si_props ["media.class"] ~= "Stream/Output/Audio" then return end
    local best, bestSerial = nil, -1
    for lnkbl in om:iterate { type = "SiLinkable", Constraint { "media.class", "=", "Audio/Sink" } } do
      local node = lnkbl:get_associated_proxy ("node")
      local props = node and node.properties
      local serial = props and tonumber (props ["object.serial"] or "") or -1
      if props and serial > bestSerial and ours (props, "Audio/Sink") and lutils.canLink (si_props, lnkbl) then
        best, bestSerial = lnkbl, serial
      end
    end
    if best then
      log:info (si, "Zirah Remote: to " .. tostring (best.properties ["node.name"]) .. " while it's there")
      event:set_data ("target", best)
    end
  end
}:register ()

-- A helper's client coming after its node: look again
clients_om:connect ("object-added", function (_, client)
  if tonumber (client.properties ["pipewire.sec.gid"] or "") == GID then
    rescan ("default-nodes")
    rescan ("linking")
  end
end)
