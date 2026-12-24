-- Euphoria standalone Crosshair.
-- version: 1.3.3.7
-- Lua finds the closest hitbox candidate; native world-only tracing checks visibility
-- and whether the first solid surface can be penetrated by the current weapon.

local TAB_ID = "euphoria_crosshair"
local GROUP_ID = "crosshair"

local CH = {
    NORMAL = 0,
    PEN = 1,
    ENEMY = 2,
    INTERVAL = 0.05,
    HOLD = 0.15,
}

local CONTROL = {
    enabled = "euphoria_crosshair.enabled",
    outline = "euphoria_crosshair.outline",
    kind = "euphoria_crosshair.type",
    normal = "euphoria_crosshair.color.normal",
    penetration = "euphoria_crosshair.color.penetration",
    enemy = "euphoria_crosshair.color.enemy",
}

local state = {
    enabled = false,
    outline = false,
    kind = 3,
    normal = {255, 255, 255, 255},
    penetration = {0, 255, 100, 255},
    enemy = {255, 255, 255, 255},
}

local ch_state = CH.NORMAL
local ch_next = 0
local ch_expires = 0
local ch_last_cmd = 0
local ch_has_run = false
local controls_ready = false

local ffi_mod = nil
local native_lib = nil
local native_scratch = nil
local native_ready = false
local native_faulted = false
local cached_weapon_id = nil
local cached_weapon_supported = false
local function protected(fn, limits)
    return api.protect(fn, limits)
end

local function color_from_value(value, fallback)
    if type(value) ~= "table" then
        return fallback
    end

    local r = tonumber(value[1] or value.r)
    local g = tonumber(value[2] or value.g)
    local b = tonumber(value[3] or value.b)
    local a = tonumber(value[4] or value.a)
    if not r or not g or not b then
        return fallback
    end

    local function channel(v)
        v = math.floor(v + 0.5)
        if v < 0 then return 0 end
        if v > 255 then return 255 end
        return v
    end

    return {channel(r), channel(g), channel(b), channel(a or 255)}
end

local function create_control(kind, id, label, default, min_or_options, maximum)
    local ok, _, created_id = protected(function()
        return ui.create(kind, id, label, default, min_or_options, maximum)
    end)
    if not ok or type(created_id) ~= "string" or created_id == "" then
        return false
    end

    local attach_ok = protected(function()
        return ui.attach_tab(created_id, TAB_ID, GROUP_ID)
    end)
    return attach_ok == true
end

local function create_controls()
    local tab_ok, _, tab_id = protected(function()
        return ui.create_tab(TAB_ID, "Crosshair")
    end)
    if not tab_ok or (tab_id ~= nil and tab_id ~= TAB_ID) then
        return false
    end

    local group_ok, _, group_id = protected(function()
        return ui.create_tab_group(TAB_ID, GROUP_ID, "Crosshair", 1)
    end)
    if not group_ok or (group_id ~= nil and group_id ~= GROUP_ID) then
        return false
    end

    local created = true
    created = create_control("checkbox", CONTROL.enabled, "Crosshair", false) and created
    created = create_control("checkbox", CONTROL.outline, "Black outline", false) and created
    created = create_control("combo", CONTROL.kind, "Type", 3, {"Dot", "Small", "Plus"}) and created
    created = create_control("color", CONTROL.normal, "Normal color", {255, 255, 255, 255}) and created
    created = create_control("color", CONTROL.penetration, "Penetration Color", {0, 255, 100, 255}) and created
    created = create_control("color", CONTROL.enemy, "On enemy", {255, 255, 255, 255}) and created

    return created
end

local function pull_controls()
    if not controls_ready then return end

    local ok, _, enabled, outline, kind, normal, penetration, enemy = protected(function()
        return ui.get(CONTROL.enabled),
            ui.get(CONTROL.outline),
            ui.get(CONTROL.kind),
            ui.get(CONTROL.normal),
            ui.get(CONTROL.penetration),
            ui.get(CONTROL.enemy)
    end)
    if not ok then return end

    if enabled ~= nil then state.enabled = enabled == true end
    if outline ~= nil then state.outline = outline == true end

    local selected = math.floor(tonumber(kind) or 3)
    if selected < 1 then selected = 1 end
    if selected > 3 then selected = 3 end
    state.kind = selected

    state.normal = color_from_value(normal, state.normal)
    state.penetration = color_from_value(penetration, state.penetration)
    state.enemy = color_from_value(enemy, state.enemy)
end

local function get_ffi()
    local loaded = rawget(_G, "ffi")
    if loaded then return loaded end

    local ok, _, required = protected(function()
        return require("ffi")
    end)
    if ok then return required end
    return nil
end

local function load_native()
    local ok, _, result = protected(function()
        ffi_mod = get_ffi()
        if not ffi_mod then
            error("FFI is unavailable")
        end

        local cdef_ok, cdef_error = protected(function()
            ffi_mod.cdef[[
                unsigned long __stdcall GetEnvironmentVariableW(
                    const unsigned short* name,
                    unsigned short* buffer,
                    unsigned long size
                );
                int __stdcall WideCharToMultiByte(
                    unsigned int code_page,
                    unsigned long flags,
                    const unsigned short* wide_text,
                    int wide_length,
                    char* output,
                    int output_size,
                    const char* default_char,
                    int* used_default_char
                );
                unsigned int __cdecl crosshair_api_version(void);
                int __cdecl crosshair_self_test(void);
                int __cdecl crosshair_weapon_supported(int weapon_item_id);
                int __cdecl crosshair_probe_first_surface(
                    const float* eye,
                    const float* forward,
                    int weapon_item_id,
                    float probe_distance,
                    float weapon_range
                );
                void __cdecl crosshair_shutdown(void);
            ]]
        end)
        if not cdef_ok and not tostring(cdef_error or ""):lower():find("redef", 1, true) then
            error("FFI declarations failed: " .. tostring(cdef_error))
        end

        -- os.getenv is not exposed by the RazeClub Lua sandbox. Resolve
        -- LOCALAPPDATA through the documented WinAPI FFI route instead.
        local kernel32 = ffi_mod.load("kernel32.dll")
        local local_appdata_name = ffi_mod.new("unsigned short[13]", {
            76, 79, 67, 65, 76, 65, 80, 80, 68, 65, 84, 65, 0
        })
        local wide_buffer = ffi_mod.new("unsigned short[32768]")
        local wide_length = tonumber(kernel32.GetEnvironmentVariableW(
            local_appdata_name, wide_buffer, 32768))
        if not wide_length or wide_length <= 0 or wide_length >= 32768 then
            error("Could not read LOCALAPPDATA with GetEnvironmentVariableW")
        end

        local utf8_length = tonumber(kernel32.WideCharToMultiByte(
            65001, 0, wide_buffer, wide_length, nil, 0, nil, nil))
        if not utf8_length or utf8_length <= 0 or utf8_length > 131072 then
            error("Could not size the UTF-8 LOCALAPPDATA path")
        end

        local utf8_buffer = ffi_mod.new("char[?]", utf8_length + 1)
        local converted_length = tonumber(kernel32.WideCharToMultiByte(
            65001, 0, wide_buffer, wide_length,
            utf8_buffer, utf8_length, nil, nil))
        if converted_length ~= utf8_length then
            error("LOCALAPPDATA UTF-8 conversion was incomplete")
        end

        local local_appdata = ffi_mod.string(utf8_buffer, utf8_length)
        local dll_path = local_appdata .. "/skeet/native/penetration.dll"

        -- Load only the canonical native path. Do not silently fall back to
        -- relative paths: that made the script appear functional with no DLL.
        local library = ffi_mod.load(dll_path)
        local version = tonumber(library.crosshair_api_version())
        if version ~= 35 then
            error("penetration.dll API mismatch (expected 35, got " .. tostring(version) .. ")")
        end

        if tonumber(library.crosshair_self_test()) ~= 1 then
            error("penetration.dll self-test failed")
        end

        -- Native signature resolution is queued by crosshair_api_version().
        -- The resolver holds a temporary DLL reference and releases it when
        -- its worker exits; shutdown joins that worker before ffi.load is freed.
        local scratch = {
            eye = ffi_mod.new("float[3]"),
            forward = ffi_mod.new("float[3]"),
        }

        return {
            library = library,
            scratch = scratch,
        }
    end, {instructions = 2000000, time_ms = 250})

    if not ok or type(result) ~= "table" then
        native_ready = false
        native_faulted = false
        native_lib = nil
        native_scratch = nil
        return false
    end

    native_lib = result.library
    native_scratch = result.scratch
    native_ready = true
    native_faulted = false
    cached_weapon_id = nil
    cached_weapon_supported = false
    return true
end

local function valid_vector3(value)
    return value ~= nil
        and tonumber(value.x) ~= nil
        and tonumber(value.y) ~= nil
        and tonumber(value.z) ~= nil
end

local function ray_sphere_entry(eye, forward, center, radius)
    local mx = eye.x - center.x
    local my = eye.y - center.y
    local mz = eye.z - center.z
    local b = mx * forward.x + my * forward.y + mz * forward.z
    local c = mx * mx + my * my + mz * mz - radius * radius
    if c <= 0 then return 0 end
    local h = b * b - c
    if h < 0 then return nil end
    local t = -b - math.sqrt(h)
    if t < 0 then return nil end
    return t
end

local function lua_ray_hit(eye, forward, hitbox, max_distance)
    if not valid_vector3(hitbox.capsule_a)
        or not valid_vector3(hitbox.capsule_b) then
        return false, 0
    end

    local radius = tonumber(hitbox.radius) or 0
    if radius <= 0 then return false, 0 end

    local ax, ay, az = hitbox.capsule_a.x, hitbox.capsule_a.y, hitbox.capsule_a.z
    local bx, by, bz = hitbox.capsule_b.x, hitbox.capsule_b.y, hitbox.capsule_b.z
    local bax, bay, baz = bx - ax, by - ay, bz - az
    local oax, oay, oaz = eye.x - ax, eye.y - ay, eye.z - az

    local baba = bax * bax + bay * bay + baz * baz
    if baba <= 1e-8 then
        local t = ray_sphere_entry(eye, forward, hitbox.capsule_a, radius)
        return t ~= nil and t <= max_distance, t or 0
    end

    local eye_projection = (oax * bax + oay * bay + oaz * baz) / baba
    if eye_projection < 0 then eye_projection = 0 elseif eye_projection > 1 then eye_projection = 1 end
    local eye_dx = oax - eye_projection * bax
    local eye_dy = oay - eye_projection * bay
    local eye_dz = oaz - eye_projection * baz
    if eye_dx * eye_dx + eye_dy * eye_dy + eye_dz * eye_dz <= radius * radius then
        return true, 0
    end

    local bard = bax * forward.x + bay * forward.y + baz * forward.z
    local baoa = bax * oax + bay * oay + baz * oaz
    local rdoa = forward.x * oax + forward.y * oay + forward.z * oaz
    local oaoa = oax * oax + oay * oay + oaz * oaz
    local aa = baba - bard * bard
    local bb = baba * rdoa - baoa * bard
    local cc = baba * oaoa - baoa * baoa - radius * radius * baba
    local h = bb * bb - aa * cc

    local best = nil
    if aa > 1e-8 and h >= 0 then
        local t = (-bb - math.sqrt(h)) / aa
        local y = baoa + t * bard
        if t >= 0 and y > 0 and y < baba then
            best = t
        end
    end

    local ta = ray_sphere_entry(eye, forward, hitbox.capsule_a, radius)
    if ta ~= nil then
        local ya = baoa + ta * bard
        if ya <= 0 and (best == nil or ta < best) then best = ta end
    end

    local tb = ray_sphere_entry(eye, forward, hitbox.capsule_b, radius)
    if tb ~= nil then
        local yb = baoa + tb * bard
        if yb >= baba and (best == nil or tb < best) then best = tb end
    end

    if best == nil or best > max_distance then return false, 0 end
    return true, best
end

local function scan_enemy_target(eye, forward, max_distance)
    local ok, _, players = protected(function()
        return entity.players(true)
    end)
    if not ok or type(players) ~= "table" then return nil end

    local best = nil
    for _, player in ipairs(players) do
        if player.alive == true and player.id ~= nil and valid_vector3(player.origin) then
            local dx = player.origin.x - eye.x
            local dy = player.origin.y - eye.y
            local dz = player.origin.z - eye.z
            local broadphase_range = max_distance + 128.0
            if dx * dx + dy * dy + dz * dz < broadphase_range * broadphase_range then
                local hitboxes_ok, _, hitbox_data = protected(function()
                    return combat.hitboxes(player.id)
                end)
                if hitboxes_ok and hitbox_data and type(hitbox_data.hitboxes) == "table" then
                    for _, hitbox in ipairs(hitbox_data.hitboxes) do
                        local hit, distance = lua_ray_hit(eye, forward, hitbox, max_distance)
                        if hit and (best == nil or distance < best.distance) then
                            best = {distance = distance}
                        end
                    end
                end
            end
        end
    end
    return best
end

local function scan_crosshair()
    local context = combat.context()
    local command = cmd.get()
    if not context or context.valid ~= true or not command or not command.angles or not context.eye then
        return CH.NORMAL
    end

    local eye = context.eye
    local forward = math.angle_vectors(command.angles)
    if not forward or not forward.x or not forward.y or not forward.z then
        return CH.NORMAL
    end
    local forward_length = math.sqrt(
        forward.x * forward.x + forward.y * forward.y + forward.z * forward.z)
    if forward_length <= 1e-8 then return CH.NORMAL end
    forward = {
        x = forward.x / forward_length,
        y = forward.y / forward_length,
        z = forward.z / forward_length,
    }

    local current_item_id = tonumber(context.item_id) or -1
    local weapon_range = tonumber(context.range) or 0

    if not native_ready or native_faulted or not native_lib or not native_scratch
        or weapon_range <= 1 then
        return CH.NORMAL
    end

    if current_item_id ~= cached_weapon_id then
        cached_weapon_id = current_item_id
        local supported_ok, _, supported = protected(function()
            return native_lib.crosshair_weapon_supported(current_item_id)
        end)
        cached_weapon_supported = supported_ok and tonumber(supported) == 1 or false
    end
    if not cached_weapon_supported then
        return CH.NORMAL
    end

    -- Find the nearest geometric hitbox candidate. The native world-only trace
    -- below decides whether that candidate is directly visible or separated
    -- from the eye by a penetrable/blocked surface.
    local target = scan_enemy_target(eye, forward, weapon_range)
    -- DLL traces the complete weapon range so UpdateValue fractions share the
    -- same scale as BulletStats.range. target.distance is passed only as a
    -- cutoff: surfaces behind a directly visible target are ignored.
    local probe_distance = target and target.distance or weapon_range
    if not probe_distance or probe_distance <= 0 or probe_distance > weapon_range then
        return CH.NORMAL
    end

    local scratch = native_scratch
    scratch.eye[0], scratch.eye[1], scratch.eye[2] = eye.x, eye.y, eye.z
    scratch.forward[0], scratch.forward[1], scratch.forward[2] = forward.x, forward.y, forward.z

    -- The DLL export is noexcept and has its own C++/SEH fault boundary.
    -- Keep this as a direct FFI call: wrapping the native call in api.protect()
    -- regressed v20 at the FFI/protection boundary on the first AWP probe.
    local probe_result = native_lib.crosshair_probe_first_surface(
        scratch.eye, scratch.forward, current_item_id, probe_distance, weapon_range)
    local probe_value = tonumber(probe_result)
    if probe_value == 1 then
        return CH.PEN
    end
    if probe_value == 0 and target then
        return CH.ENEMY
    end

    -- Status 2 means a solid first surface blocks this weapon. It must never
    -- be misreported as an enemy hit merely because a hitbox is behind it.
    return CH.NORMAL
end

local function draw_crosshair()
    if not state.enabled or not ch_has_run then return end

    local player = entity.local_player()
    if not player or player.alive ~= true then return end

    local now = client.time()
    if now - ch_last_cmd > 0.5 then return end
    if now > ch_expires then ch_state = CH.NORMAL end
    if ui and type(ui.is_menu_opened) == "function" and ui.is_menu_opened() then
        return
    end

    local width, height = render.screen_size()
    if not width or not height or width <= 0 or height <= 0 then return end

    -- Pixel-aligned filled rectangles avoid the antialiasing and apparent
    -- 2-pixel stroke produced by line/circle primitives.
    local center_x = math.floor(width * 0.5)
    local center_y = math.floor(height * 0.5)
    local half = math.max(0, math.min(2, state.kind - 1))
    local span = half * 2 + 1

    local color = state.normal
    if ch_state == CH.PEN then
        color = state.penetration
    elseif ch_state == CH.ENEMY then
        color = state.enemy
    end

    local foreground = {
        color[1] or 255,
        color[2] or 255,
        color[3] or 255,
        color[4] or 255,
    }

    if state.outline then
        local outline = {0, 0, 0, foreground[4]}
        if half == 0 then
            render.rect(center_x - 1, center_y - 1, 3, 3, outline, true)
        else
            -- The two 3-pixel bars form a one-pixel black border around the
            -- cross; the foreground itself remains exactly one pixel thick.
            render.rect(center_x - half - 1, center_y - 1, span + 2, 3, outline, true)
            render.rect(center_x - 1, center_y - half - 1, 3, span + 2, outline, true)
        end
    end

    if half == 0 then
        render.rect(center_x, center_y, 1, 1, foreground, true)
        return
    end

    render.rect(center_x - half, center_y, span, 1, foreground, true)
    render.rect(center_x, center_y - half, 1, span, foreground, true)
end

local function on_pre_rage()
    ch_last_cmd = client.time()
    ch_has_run = true
    if not state.enabled then
        ch_state = CH.NORMAL
        return
    end

    local now = client.time()
    if now < ch_next then return end
    ch_next = now + CH.INTERVAL
    -- The native export is noexcept and has its own SEH/C++ guards.
    -- Keep the scan outside api.protect() to preserve the direct FFI call path.
    local result = scan_crosshair()
    if type(result) == "number" then
        ch_state = result
    else
        ch_state = CH.NORMAL
    end
    ch_expires = now + CH.HOLD
end

local function on_paint()
    pull_controls()
    if not state.enabled then
        return
    end
    draw_crosshair()
end

local function on_shutdown()
    if native_lib then
        protected(function()
            native_lib.crosshair_shutdown()
        end)
    end

    -- Release every Lua reference to the ffi.load namespace only after native
    -- shutdown has drained exported calls and joined the resolver worker.
    native_scratch = nil
    native_lib = nil
    native_ready = false
    native_faulted = false
    cached_weapon_id = nil
    cached_weapon_supported = false
    ffi_mod = nil

    protected(function()
        collectgarbage("collect")
        collectgarbage("collect")
    end)

    protected(function()
        ui.remove_tab(TAB_ID)
    end)
end

controls_ready = create_controls()
if controls_ready then
    pull_controls()
end

load_native()

protected(function()
    return events.on("pre_rage", on_pre_rage)
end)
protected(function()
    return events.on("paint", on_paint)
end)
protected(function()
    return events.on("shutdown", on_shutdown)
end)
