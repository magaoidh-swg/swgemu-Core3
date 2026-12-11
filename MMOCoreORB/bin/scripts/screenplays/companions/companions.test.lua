-- Run with: lua companions.test.lua
-- Stubs the server globals companions.lua touches at load.

local failed = 0

local function eq(actual, expected, label)
	if actual ~= expected then
		failed = failed + 1
		io.stderr:write("FAIL " .. label .. "\n  actual: " .. tostring(actual) .. "\n  expected: " .. tostring(expected) .. "\n")
	end
end

local function truthy(value, label)
	if not value then
		failed = failed + 1
		io.stderr:write("FAIL " .. label .. "\n")
	end
end

PlayerTriggers = {
	playerLoggedIn = function() end,
	playerLoggedOut = function() end,
}
function registerScreenPlay() end

local dir = arg[0]:match("^(.*)[/\\]") or "."
dofile(dir .. "/companions.lua")

eq(Companions.validName("Dele"), true, "Dele is a name")
eq(Companions.validName("O'Brien"), true, "apostrophe")
eq(Companions.validName("Anne-Marie"), true, "hyphen")
eq(Companions.validName("Dele\nTolo"), false, "newline is not a name")
eq(Companions.validName(""), false, "empty")

local ids = {}
for _, option in ipairs(Companions.OPTIONS) do
	truthy(ids[option.id] == nil, "duplicate radial " .. tostring(option.id))
	ids[option.id] = option.label
end
eq(ids[44], "Call", "call id")
eq(ids[59], "Dismiss", "dismiss id")
eq(ids[38], "Join group", "join id")
eq(ids[39], "Leave group", "leave id")
eq(ids[46], "Follow", "follow id")
eq(ids[47], "Stay", "stay id")

-- Waits travel in the event argument and results are found without Lua state.
local packed = Companions.packWait({ id = "c1-2-3", tries = 4, action = "follow", accountId = 1, target = "Varo", success = "Varo is following you." })
local back = Companions.unpackWait(packed)
eq(back.id, "c1-2-3", "wait id")
eq(back.tries, 4, "wait tries")
eq(back.action, "follow", "wait action")
eq(back.accountId, 1, "wait account")
eq(back.target, "Varo", "wait target")
eq(back.success, "Varo is following you.", "wait success")
eq(Companions.unpackWait(Companions.packWait({ id = "x", action = "call", target = "Tolo" })).success, nil, "no success text")
eq(Companions.unpackWait("c1"), nil, "old style id is ignored")
do
	local path = os.tmpname()
	local f = io.open(path, "w")
	f:write('{"id":"a","ok":true,"detail":"following"}\n{"id":"b","ok":false,"detail":"no"}\n{"id":"c","ok":tr')
	f:close()
	local saved = Companions.resultPath
	Companions.resultPath = path
	eq(Companions:findResult("a").detail, "following", "find first")
	eq(Companions:findResult("b").ok, false, "find second")
	eq(Companions:findResult("c"), nil, "partial line is not a result")
	eq(Companions:findResult("zz"), nil, "missing")
	Companions.resultPath = saved
	os.remove(path)
end
local roots = 0
for _, option in ipairs(Companions.OPTIONS) do
	if option.parent == nil then roots = roots + 1 else truthy(ids[option.parent] ~= nil, "parent exists " .. option.label) end
end
truthy(roots <= 7, "first ring fits with Destroy")
eq(ids[69], "Assist", "assist id")
eq(ids[70], "Passive", "passive id")
eq(ids[71], "Set home", "set home id")
eq(ids[72], "Clear home", "clear home id")
eq(ids[20], "Commands", "sui id")

local function ctx(overrides)
	return {
		caller = "Dele",
		target = "Tolo",
		accountId = "3",
		known = true,
		self = false,
		online = false,
		called = false,
		home = false,
		grouped = false,
		key = "3:tolo",
		selfName = overrides,
	}
end

-- merge overrides onto a fresh context
local function decide(overrides, action, stance, kind)
	local base = ctx()
	for key, value in pairs(overrides or {}) do base[key] = value end
	return Companions.decide(base, action, stance, kind)
end

local call = decide({}, "call")
eq(call.ok, true, "call ok")
eq(call.request, "call", "call requests a login")
eq(call.where, "player", "call defaults to the player")
eq(call.message, "Calling Tolo.", "call message")

local home = decide({ home = true }, "call")
eq(home.where, "home", "home call")
eq(home.message, "Calling Tolo home.", "home message")

local busy = decide({ online = true, called = false }, "call")
eq(busy.ok, false, "real login is not called")
truthy(busy.message:find("already logged in", 1, true) ~= nil, "already logged in")

local move = decide({ online = true, called = true }, "call")
eq(move.place, true, "second call moves an existing companion")
eq(move.request, nil, "second call does not start another client")

local stranger = decide({ known = false, target = "Nope" }, "call")
eq(stranger.ok, false, "other account")

local myself = decide({ self = true, target = "Dele" }, "follow")
eq(myself.ok, false, "not yourself")

local early = decide({}, "follow")
eq(early.ok, false, "follow before call")

local summoned = { online = true, called = true, grouped = true }
eq(decide(summoned, "follow").request, "follow", "follow")
eq(decide(summoned, "stay").request, "stay", "stay")
eq(decide(summoned, "stance", "assist").stance, "assist", "assist")
eq(decide(summoned, "stance", "aggressive").ok, false, "no aggressive stance")
eq(decide(summoned, "join").success:find("/invite Tolo", 1, true) ~= nil, true, "join tells the player to invite")
eq(decide({ online = true, called = true, grouped = false }, "leave").ok, false, "leave when ungrouped")

forceGroupJoin = function(leader, member)
	return leader == "caller" and member == "target"
end
forceGroupLeave = function(member)
	return member == "target"
end
local boundJoin = decide(summoned, "join")
eq(boundJoin.localAction, "groupJoin", "join uses forceGroupJoin")
eq(boundJoin.request, nil, "join does not ask the manager")
eq(boundJoin.success, "Tolo has joined your group.", "join success names the member")
local boundLeave = decide(summoned, "leave")
eq(boundLeave.localAction, "groupLeave", "leave uses forceGroupLeave")
eq(boundLeave.request, nil, "leave does not ask the manager")
eq(Companions.tryGroupJoin("caller", "target"), true, "tryGroupJoin true")
eq(Companions.tryGroupJoin("caller", "nope"), false, "tryGroupJoin false")
eq(Companions.tryGroupJoin(nil, "target"), false, "tryGroupJoin needs both")
eq(Companions.tryGroupLeave("target"), true, "tryGroupLeave true")
eq(Companions.tryGroupLeave("other"), false, "tryGroupLeave false")
forceGroupJoin = function() return 1 end
eq(Companions.tryGroupJoin("caller", "target"), true, "tryGroupJoin accepts 1")
forceGroupJoin = nil
forceGroupLeave = nil
eq(decide(summoned, "join").request, "join", "join falls back when the binding is absent")
eq(decide(summoned, "leave").request, "leave", "leave falls back when the binding is absent")
eq(decide({}, "setHome").ok, false, "set home before call")
eq(decide(summoned, "setHome").localAction, "setHome", "set home")
eq(decide({ home = true }, "clearHome").localAction, "clearHome", "clear home")
eq(decide({}, "clearHome").ok, false, "clear when unset")

local line = Companions.requestLine({
	id = "c1", ts = 10, action = "stance", accountId = 3, caller = "Dele", target = "Tolo", stance = "passive",
})
eq(line:find("\n", 1, true), nil, "request is one line")
local parsed = Companions.parseResult('{"id":"c1","ok":false,"detail":"manager down"}')
eq(parsed.ok, false, "result ok")
eq(parsed.detail, "manager down", "result detail")

local tmp = os.tmpname()
os.remove(tmp)
os.execute('mkdir -p "' .. tmp .. '"')
Companions.statePath = tmp .. "/state.txt"
local state = Companions.blankState()
Companions.remember(state, "3", "Dele")
Companions.remember(state, "3", "Tolo")
Companions.remember(state, "3", "Dele")
state.homes[Companions.key("3", "Tolo")] = {
	accountId = "3", name = "Tolo", zone = "tatooine", x = -12.5, y = 4, z = 1.25, cell = 1082877,
}
state.called[Companions.key("3", "Varo")] = { accountId = "3", name = "Varo", caller = "Dele" }
state.pending[Companions.key("3", "Lyra")] = {
	accountId = "3", name = "Lyra", caller = "Dele", zone = "tatooine",
	x = 1, y = 2, z = 3, cell = 0, exp = os.time() - 10, where = "player",
}
state.pending[Companions.key("3", "Shae")] = {
	accountId = "3", name = "Shae", caller = "Dele", zone = "tatooine",
	x = 1, y = 2, z = 3, cell = 0, exp = os.time() + 60, where = "home",
}
truthy(Companions.saveState(state, Companions.statePath), "save state")
local loaded = Companions.loadState(Companions.statePath)
eq(#loaded.accounts["3"], 2, "account remembers each name once")
eq(loaded.homes[Companions.key("3", "Tolo")].cell, 1082877, "home cell")
eq(loaded.homes[Companions.key("3", "Tolo")].x, -12.5, "home x")
eq(loaded.called[Companions.key("3", "Varo")].caller, "Dele", "called caller")
eq(loaded.pending[Companions.key("3", "Lyra")], nil, "expired pending is dropped")
eq(loaded.pending[Companions.key("3", "Shae")].where, "home", "pending where")

local resultFile = tmp .. "/results.jsonl"
Companions.resultPath = resultFile
Companions.inbox = {}
Companions:seekResults()
local rf = io.open(resultFile, "w")
rf:write('{"id":"a","ok":true,"detail":"online"}\n{"id":"b","ok":false,"detail":"nope"}')
rf:close()
Companions:readResults()
eq(Companions.inbox["a"].detail, "online", "first result")
eq(Companions.inbox["b"], nil, "partial line is held")
local rf2 = io.open(resultFile, "a")
rf2:write("\n")
rf2:close()
Companions:readResults()
eq(Companions.inbox["b"].ok, false, "partial line completes")

os.execute('rm -rf "' .. tmp .. '"')

local function skills(set)
	return function(name) return set[name] == true end
end

eq(Companions.chooseProfile(skills({})), "idle", "no profession is idle")
eq(Companions.chooseProfile(skills({ social_dancer_novice = true })), "entertainer", "dancer")
eq(Companions.chooseProfile(skills({ social_musician_novice = true })), "entertainer", "musician")
eq(Companions.chooseProfile(skills({ science_doctor_novice = true })), "doctor", "doctor")
eq(Companions.chooseProfile(skills({ science_medic_novice = true })), "doctor", "medic")
eq(Companions.chooseProfile(skills({ science_combatmedic_novice = true })), "doctor", "combat medic without a combat tree")
eq(Companions.chooseProfile(skills({ combat_brawler_novice = true })), "combat", "brawler")
eq(Companions.chooseProfile(skills({
	combat_brawler_novice = true,
	science_doctor_novice = true,
	social_dancer_novice = true,
})), "combat", "combat wins over doctor and entertainer")
eq(Companions.chooseProfile(skills({
	science_combatmedic_novice = true,
	combat_marksman_novice = true,
})), "combat", "marksman plus combat medic is combat")
eq(Companions.chooseProfile(skills({
	social_entertainer_novice = true,
	science_doctor_novice = true,
})), "entertainer", "entertainer before doctor when there is no combat")
eq(Companions.chooseProfile(skills({ force_discipline_light_saber_novice = true })), "combat", "saber discipline is combat")

local function grant(set)
	return function(name) return set[name] == true end
end

local function all()
	return true
end

local saber = Companions.buildRotation("saber1", all)
eq(#saber, 6, "saber rotation is six")
eq(saber[1].name, "saber1hflurry2", "strongest saber special first")
eq(saber[6].name, "saber1hhit1", "saber rotation ends with the basic")
eq(saber[1].minIntervalMs, 1000, "rotation interval")
local seen = {}
for _, step in ipairs(saber) do
	truthy(seen[step.name] == nil, "saber command once " .. step.name)
	seen[step.name] = true
end

local partial = Companions.buildRotation("saber1", grant({ saber1hhit3 = true, saber1hhit1 = true, saber1hflurry2 = false }))
eq(#partial, 2, "only granted saber commands")
eq(partial[1].name, "saber1hhit3", "granted special before basic")
eq(partial[2].name, "saber1hhit1", "basic still last")

local basicOnly = Companions.buildRotation("rifle", grant({ strafeshot1 = true }))
eq(#basicOnly, 1, "rifle basic alone")
eq(basicOnly[1].name, "strafeshot1", "rifle basic name")

local none = Companions.buildRotation("pistol", grant({}))
eq(#none, 0, "no pistol commands and no attack")

local fallback = Companions.buildRotation("pistol", grant({ attack = true }))
eq(#fallback, 1, "attack fills an empty pistol rotation")
eq(fallback[1].name, "attack", "fallback attack")

local acid = Companions.buildRotation("heavy_acid", all)
eq(acid[1].name, "fireacidcone2", "acid cone first")
eq(acid[#acid].name, "fireacidsingle1", "acid basic last")
truthy(#acid <= 6, "acid rotation cap")

eq(Companions.weaponClass(0x2000, ""), "saber1", "one-handed saber bit")
eq(Companions.weaponClass(0x4000, ""), "saber2", "two-handed saber bit")
eq(Companions.weaponClass(0x8000, ""), "saberpole", "polearm saber bit")
eq(Companions.weaponClass(0x10, ""), "unarmed", "unarmed bit")
eq(Companions.weaponClass(0x20, ""), "onehand", "one-handed melee bit")
eq(Companions.weaponClass(0x40, ""), "twohand", "two-handed melee bit")
eq(Companions.weaponClass(0x80, ""), "polearm", "polearm bit")
eq(Companions.weaponClass(0x100, "object/weapon/ranged/pistol/pistol_cdef.iff"), "pistol", "pistol bit")
eq(Companions.weaponClass(0x200, ""), "carbine", "carbine bit")
eq(Companions.weaponClass(0x400, ""), "rifle", "rifle bit")
eq(Companions.weaponClass(0x2, "object/weapon/ranged/heavy/heavy_acid_beam.iff"), "heavy_acid", "acid beam path")
eq(Companions.weaponClass(0x2, "object/weapon/ranged/heavy/heavy_lightning_beam.iff"), "heavy_lightning", "lightning beam path")
eq(Companions.weaponClass(0x2, "object/weapon/ranged/heavy/heavy_particle_beam.iff"), "heavy_particle", "particle beam path")
eq(Companions.weaponClass(0x8, "object/weapon/ranged/rifle/rifle_flame_thrower.iff"), "heavy_flame", "flamethrower is special heavy")
eq(Companions.weaponClass(0x2, "object/weapon/ranged/heavy/heavy_rocket_launcher.iff"), "heavy_rocket", "rocket path")
eq(Companions.weaponClass(nil, ""), "unknown", "missing weapon type")

eq(Companions.fightingRange("rifle", 50), 50, "ideal range wins")
eq(Companions.fightingRange("rifle", nil), 50, "rifle fallback")
eq(Companions.fightingRange("saber1", 0), 3, "zero ideal uses the melee fallback")
eq(Companions.fightingRange("pistol", 15.2), 15, "range rounds to metres")

local dance, music = Companions.choosePerformance(grant({
	["startDance+basic"] = true,
	["startDance+lyrical"] = true,
	["startMusic+starwars1"] = true,
	["startMusic+virtuoso"] = true,
}))
eq(dance, "basic", "first granted dance")
eq(music, "starwars1", "first granted song")
local noShow, noSong = Companions.choosePerformance(grant({}))
eq(noShow, nil, "no dance")
eq(noSong, nil, "no song")

local function labels(rows)
	local text = {}
	local ids = {}
	for _, row in ipairs(rows) do
		table.insert(text, row.label)
		truthy(row.id >= 69 and row.id <= 77, "child id " .. tostring(row.id))
		truthy(ids[row.id] == nil, "menu id once " .. tostring(row.id))
		ids[row.id] = true
	end
	truthy(#rows <= 9, "at most nine children")
	return table.concat(text, "|")
end

eq(labels(Companions.playerMenu("combat", { dance = "basic", music = "starwars1" }, true)), "Follow|Stay|Dismiss|Assist|Passive", "grouped combat menu")
eq(labels(Companions.playerMenu("combat", {}, false)), "Follow|Stay|Dismiss|Assist|Passive|Join group", "combat offers join when ungrouped")
eq(labels(Companions.playerMenu("entertainer", { dance = "basic", music = "starwars1" }, true)), "Follow|Stay|Dismiss|Dance|Play music|Stop performing", "entertainer performs")
eq(labels(Companions.playerMenu("entertainer", { dance = "basic" }, false)), "Follow|Stay|Dismiss|Dance|Stop performing|Join group", "dance without music")
eq(labels(Companions.playerMenu("entertainer", {}, true)), "Follow|Stay|Dismiss|Stop performing", "stop even with no pieces")
eq(labels(Companions.playerMenu("doctor", {}, true)), "Follow|Stay|Dismiss", "doctor menu")
eq(labels(Companions.playerMenu("idle", {}, false)), "Follow|Stay|Dismiss|Join group", "idle menu")
eq(Companions.PLAYER_ROOT, 68, "companion root id")

local combatOptions = Companions.optionsFor("combat", {
	range = 3,
	rotation = { { name = "saber1hhit1", minIntervalMs = 1000 } },
})
local callLine = Companions.requestLine({
	id = "c1796945816-1-123456",
	ts = 1796945816000,
	action = "call",
	accountId = 1,
	caller = "Dele",
	target = "Tolo",
	targetOid = "281474994616191",
	session = "sess-test",
	profile = "combat",
	optionsJson = Companions.encodeOptions("combat", combatOptions),
})
eq(callLine:find("\n", 1, true), nil, "call request is one line")
truthy(callLine:find('"action":"call"', 1, true) ~= nil, "call action")
truthy(callLine:find('"targetOid":"281474994616191"', 1, true) ~= nil, "call oid")
truthy(callLine:find('"session":"sess-test"', 1, true) ~= nil, "call session")
truthy(callLine:find('"profile":"combat"', 1, true) ~= nil, "call profile")
truthy(callLine:find('"stance":"assist"', 1, true) ~= nil, "call stance")
truthy(callLine:find('"followDistance":2', 1, true) ~= nil, "call follow distance")
truthy(callLine:find('"range":3', 1, true) ~= nil, "call range")
truthy(callLine:find('"name":"saber1hhit1"', 1, true) ~= nil, "call rotation")
truthy(callLine:find('"minIntervalMs":1000', 1, true) ~= nil, "call interval")

local noSession = Companions.requestLine({
	id = "c1", ts = 10, action = "dismiss", accountId = 3, caller = "Dele", target = "Tolo",
})
eq(noSession:find("session", 1, true), nil, "dismiss has no session")
eq(noSession:find("profile", 1, true), nil, "dismiss has no profile")
eq(noSession:find("targetOid", 1, true), nil, "dismiss has no oid")

local configure = Companions.requestLine({
	id = "c2", ts = 11, action = "configure", accountId = 3, caller = "Dele", target = "Tolo",
	targetOid = "55", profile = "entertainer",
	optionsJson = Companions.encodeOptions("entertainer", { dance = "basic", music = nil }),
})
truthy(configure:find('"action":"configure"', 1, true) ~= nil, "configure action")
truthy(configure:find('"dance":"basic"', 1, true) ~= nil, "configure dance")
truthy(configure:find('"music":null', 1, true) ~= nil, "configure music null")
eq(configure:find("session", 1, true), nil, "configure has no session")

local doctorLine = Companions.encodeOptions("doctor", Companions.optionsFor("doctor", {
	range = 15,
	rotation = { { name = "attack", minIntervalMs = 1000 } },
}))
truthy(doctorLine:find('"damageThreshold":0.7', 1, true) ~= nil, "doctor threshold")
truthy(doctorLine:find('"healMind":true', 1, true) ~= nil, "doctor heal mind")
truthy(doctorLine:find('"revive":true', 1, true) ~= nil, "doctor revive")

local performLine = Companions.requestLine({
	id = "c3", ts = 12, action = "perform", accountId = 3, caller = "Dele", target = "Tolo", kind = "music",
})
truthy(performLine:find('"kind":"music"', 1, true) ~= nil, "perform kind")

local idlePlan = Companions.callPlan(nil)
eq(idlePlan.profile, "idle", "unreadable character calls as idle")
eq(idlePlan.configure, true, "unreadable character needs configure")
local readyPlan = Companions.callPlan({ profile = "doctor", options = {} })
eq(readyPlan.profile, "doctor", "readable profile is kept")
eq(readyPlan.configure, false, "readable character does not need configure")

createCompanionSession = nil
local session, bound = Companions.mintSession("3")
eq(session, nil, "no session without the binding")
eq(bound, false, "binding absent")
createCompanionSession = function() return nil end
session, bound = Companions.mintSession("3")
eq(session, nil, "nil session")
eq(bound, true, "binding present but refused")
createCompanionSession = function(id) return "sess-" .. tostring(id) end
session, bound = Companions.mintSession(3)
eq(session, "sess-3", "minted session")
eq(bound, true, "binding used")
createCompanionSession = nil

getAccountCharacters = nil
local remembered = Companions.blankState()
Companions.remember(remembered, "9", "Dele")
Companions.remember(remembered, "9", "Tolo")
Companions.rememberOid(remembered, "9", "Tolo", "42")
local fromMemory, usedBinding = Companions.roster(remembered, "9")
eq(usedBinding, false, "names are remembered when the binding is absent")
eq(#fromMemory, 2, "both remembered names")
eq(Companions.findCharacter(fromMemory, "tolo").oid, "42", "remembered oid")
local playing = Companions.others(fromMemory, "Dele")
eq(#playing, 1, "the character being played is left out")
eq(playing[1].name, "Tolo", "the other character remains")

getAccountCharacters = function(id)
	eq(id, 9, "account id passed to the binding")
	return {
		{ oid = 10, firstName = "Dele" },
		{ oid = 11, firstName = "Tolo" },
		{ oid = 12, firstName = "Lyra" },
		{ oid = 13, firstName = "not a name!" },
	}
end
local fromBinding, boundList = Companions.roster(remembered, "9")
eq(boundList, true, "binding supplies the character list")
eq(#fromBinding, 3, "invalid names are dropped")
eq(fromBinding[3].oid, "12", "binding oid")
eq(#Companions.others(fromBinding, "Dele"), 2, "every other character of the account")
getAccountCharacters = function() return {} end
local emptyList, emptyBound = Companions.roster(remembered, "9")
eq(emptyBound, true, "an empty list is still the binding")
eq(#emptyList, 0, "empty binding does not fall back to memory")
getAccountCharacters = nil

local entertainer = { online = true, called = true, profile = "entertainer", grouped = true }
eq(decide(entertainer, "perform", nil, "dance").kind, "dance", "dance request")
eq(decide(entertainer, "perform", nil, "stop").request, "perform", "stop request")
eq(decide({ online = true, called = true, profile = "combat" }, "perform", nil, "dance").ok, false, "combat does not perform")
eq(decide({ online = true, called = true, profile = "entertainer" }, "perform", nil, "bow").ok, false, "unknown performance")
eq(decide({ online = true, called = true, dismissing = true }, "call").ok, false, "no call while logging out")
eq(decide({ online = false, called = true, dismissing = true }, "call").request, "call", "call after logout")
eq(decide({ online = true, called = true }, "dismiss").request, "dismiss", "dismiss requests logout")

if failed > 0 then
	io.stderr:write(failed .. " failed\n")
	os.exit(1)
end
io.write("companions lua tests passed\n")
