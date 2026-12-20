constexpr std::string_view kBedrockPlayback = R"bedrock(
import {
    BlockPermutation, ButtonState, EnchantmentTypes, EquipmentSlot, GameMode, InputButton,
    ItemStack, StructureSaveMode, system, world,
} from "@minecraft/server";
import { ModalFormData } from "@minecraft/server-ui";
import { spawnSimulatedPlayer } from "@minecraft/server-gametest";
import clip from "./clip.js";

const tileSize = 8;
const actorTag = "bigtittes_replay_actor";
const actorPrefix = "CRActor_";
const slots = [EquipmentSlot.Mainhand, EquipmentSlot.Offhand, EquipmentSlot.Head,
    EquipmentSlot.Chest, EquipmentSlot.Legs, EquipmentSlot.Feet];
const enchantments = [
    "protection", "fire_protection", "feather_falling", "blast_protection", "projectile_protection",
    "thorns", "respiration", "depth_strider", "aqua_affinity", "sharpness", "smite", "bane_of_arthropods",
    "knockback", "fire_aspect", "looting", "efficiency", "silk_touch", "unbreaking", "fortune", "power",
    "punch", "flame", "infinity", "luck_of_the_sea", "lure", "frost_walker", "mending", "binding_curse",
    "vanishing_curse", "impaling", "riptide", "loyalty", "channeling", "multishot", "piercing",
    "quick_charge", "soul_speed", "swift_sneak", "wind_burst", "density", "breach",
];
const columns = new Map();
const tiles = new Map();
const actors = new Map();
const observers = new Map();
const frames = clip.frames;
const permutations = [];
const missing = new Set();
const [start, end] = clip.range;
let dimension;
let playhead = start;
let playing = false;
let cameraMode = 0;
let hideActors = !!clip.hideActors;
let formOpen = false;
let active = false;
let soundCursor = 0;
let particleCursor = 0;
let animationCursor = 0;
let visibleTiles = [];
let terrainCenter = "";
let lastStatus = "";
let chunkAnchor = "";
let requestedAnchor = "";
let loadingChunks = false;

const point = ([x, y, z]) => ({x, y, z});
const arrayPoint = ({x, y, z}) => [x, y, z];
const origin = value => Math.floor(value / tileSize) * tileSize;
const tileKey = (x, y, z) => `${x},${y},${z}`;
const columnKey = (x, z) => `${x},${z}`;
const positionKey = (x, y, z) => x + tileSize * (z + tileSize * y);
const blockPosition = index => ({
    x: index % tileSize,
    y: Math.floor(index / (tileSize * tileSize)),
    z: Math.floor(index / tileSize) % tileSize,
});

function bounds(entries, time) {
    let first = 0;
    let last = entries.length;
    while (first < last) {
        const mid = Math.floor((first + last) / 2);
        if (entries[mid][0] <= time) first = mid + 1;
        else last = mid;
    }
    return first;
}

function status(text) {
    if (text === lastStatus) return;
    lastStatus = text;
    for (const {player} of observers.values()) {
        if (player.isValid) player.onScreenDisplay.setActionBar(text);
    }
}

function permutation(id) {
    if (permutations[id]) return permutations[id];
    const name = clip.blocks[id];
    try {
        return permutations[id] = BlockPermutation.resolve(name);
    } catch {
        missing.add(name);
        return permutations[id] = BlockPermutation.resolve("minecraft:air");
    }
}

function indexTerrain() {
    for (const [x, y, z, runs] of clip.tiles) {
        if (y < -64 || y >= 320) continue;
        const column = columnKey(x, z);
        const tile = {x, y, z, runs, changes: [], applied: 0, placed: false, filled: 0, run: 0, left: 0};
        tiles.set(tileKey(x, y, z), tile);
        if (!columns.has(column)) columns.set(column, []);
        columns.get(column).push(tile);
    }
    for (const [time, x, y, z, id] of clip.changes) {
        const tile = tiles.get(tileKey(origin(x), origin(y), origin(z)));
        if (tile) tile.changes.push([time, positionKey(x - tile.x, y - tile.y, z - tile.z), id]);
    }
}

function terrainAround(position) {
    const x = origin(position[0]);
    const z = origin(position[2]);
    const key = columnKey(x, z);
    if (key === terrainCenter) return;
    terrainCenter = key;
    visibleTiles = [];
    for (let dx = -56; dx <= 56; dx += tileSize) {
        for (let dz = -56; dz <= 56; dz += tileSize) {
            for (const tile of columns.get(columnKey(x + dx, z + dz)) ?? []) {
                visibleTiles.push({tile, distance: Math.max(Math.abs(dx), Math.abs(dz))});
            }
        }
    }
    visibleTiles.sort((a, b) => a.distance - b.distance);
}

function buildTile(tile, budget) {
    const manager = world.structureManager;
    if (!tile.structure) {
        const key = `bigtittes_replay:tile_${tilesBuilt++}`;
        tile.structure = manager.createEmpty(key, {x: tileSize, y: tileSize, z: tileSize}, StructureSaveMode.Memory);
        tile.ids = new Uint16Array(tileSize ** 3);
    }
    while (budget > 0 && tile.filled < tile.ids.length) {
        if (!tile.left) {
            tile.id = tile.runs[tile.run++];
            tile.left = tile.runs[tile.run++];
        }
        const index = tile.filled++;
        tile.ids[index] = tile.id;
        const block = permutation(tile.id);
        // An empty structure leaves air alone, so it can also be placed into a newly generated void chunk.
        if (block.type.id !== "minecraft:air") tile.structure.setBlockPermutation(blockPosition(index), block);
        --budget;
        --tile.left;
    }
    if (tile.filled !== tile.ids.length) return budget;
    const ids = tile.ids;
    const previous = new Map();
    for (const change of tile.changes) {
        const index = change[1];
        change[3] = previous.get(index) ?? ids[index];
        previous.set(index, change[2]);
    }
    manager.place(tile.structure, dimension, {x: tile.x, y: tile.y, z: tile.z});
    manager.delete(tile.structure);
    tile.structure = undefined;
    tile.ids = undefined;
    tile.placed = true;
    return budget;
}

let tilesBuilt = 0;

function applyChange(tile, change, undo) {
    const cell = blockPosition(change[1]);
    const block = dimension.getBlock({x: tile.x + cell.x, y: tile.y + cell.y, z: tile.z + cell.z});
    if (!block) return false;
    block.setPermutation(permutation(change[undo ? 3 : 2]));
    return true;
}

function stageTerrain(time) {
    let budget = 1536;
    let ready = true;
    for (const {tile, distance} of visibleTiles) {
        try {
            if (!dimension.getBlock({x: tile.x, y: tile.y, z: tile.z})) {
                if (distance <= 16) ready = false;
                continue;
            }
            if (!tile.placed && budget > 0) budget = buildTile(tile, budget);
            if (!tile.placed) {
                if (distance <= 16) ready = false;
                continue;
            }
            const until = bounds(tile.changes, time);
            while (tile.applied > until && budget > 0 && applyChange(tile, tile.changes[tile.applied - 1], true)) {
                --tile.applied;
                --budget;
            }
            while (tile.applied < until && budget > 0 && applyChange(tile, tile.changes[tile.applied], false)) {
                ++tile.applied;
                --budget;
            }
            if (distance <= 16 && tile.applied !== until) ready = false;
        } catch {
            // The camera can outrun chunk loading. Keep the work pending until its chunk is available.
            if (distance <= 16) ready = false;
        }
    }
    return ready;
}

function loadChunks(position) {
    const x = Math.floor(position[0] / 32) * 32;
    const z = Math.floor(position[2] / 32) * 32;
    const key = columnKey(x, z);
    if (chunkAnchor === key) return true;
    if (loadingChunks || requestedAnchor === key) return false;
    requestedAnchor = key;
    loadingChunks = true;
    const manager = world.tickingAreaManager;
    const name = "bigtittes_replay:camera";
    if (manager.hasTickingArea(name)) manager.removeTickingArea(name);
    manager.createTickingArea(name, {
        dimension, from: {x: x - 48, y: -64, z: z - 48}, to: {x: x + 79, y: 319, z: z + 79},
    }).then(() => {
        chunkAnchor = key;
    }).catch(error => {
        console.warn("BigTittes Replay could not load camera chunks: " + error);
        system.runTimeout(() => { if (requestedAnchor === key) requestedAnchor = ""; }, 20);
    }).finally(() => { loadingChunks = false; });
    return false;
}

function mix(a, b, t) {
    return a + (b - a) * t;
}

function angle(a, b, t) {
    return a + ((((b - a) % 360) + 540) % 360 - 180) * t;
}

function mixPoint(a, b, t) {
    return a.map((component, axis) => mix(component, b[axis], t));
}

function distanceSquared(a, b) {
    return a.reduce((sum, component, axis) => sum + (component - b[axis]) ** 2, 0);
}

function sample(time) {
    const index = Math.max(0, bounds(frames, time) - 1);
    const frame = frames[index];
    const next = frames[index + 1];
    const cameraIndex = cameraMode === 1 ? 1 : 2;
    const camera = frame[cameraIndex];
    if (!next || next[0] - frame[0] > 500) return {camera, poses: frame[3]};
    const t = (time - frame[0]) / (next[0] - frame[0]);
    const nextCamera = next[cameraIndex];
    const smooth = cameraMode === 1 && distanceSquared(camera[0], nextCamera[0]) < 144;
    const view = smooth ? [mixPoint(camera[0], nextCamera[0], t), mix(camera[1], nextCamera[1], t),
        angle(camera[2], nextCamera[2], t), mix(camera[3], nextCamera[3], t)] : camera;
    const following = new Map(next[3].map(pose => [pose[0], pose]));
    return {camera: view, poses: frame[3].map(pose => {
        const after = following.get(pose[0]);
        if (!after || after[1] !== pose[1] || distanceSquared(pose[5], after[5]) >= 144) return pose;
        const at = pose.slice();
        at[5] = mixPoint(pose[5], after[5], t);
        at[6] = mix(pose[6], after[6], t);
        at[7] = angle(pose[7], after[7], t);
        return at;
    })};
}

function itemStack(item) {
    if (!item) return undefined;
    const [name, count, , enchanted, damage, savedEnchantments] = item;
    try {
        const stack = new ItemStack(name.includes(":") ? name : `minecraft:${name}`);
        stack.amount = Math.max(1, Math.min(stack.maxAmount, count));
        const durability = stack.getComponent("minecraft:durability");
        if (durability && damage > 0) durability.damage = Math.min(damage, durability.maxDurability);
        if (enchanted) {
            const component = stack.getComponent("minecraft:enchantable");
            if (component) {
                for (const [id, level] of savedEnchantments) {
                    const type = enchantments[id] ? EnchantmentTypes.get(enchantments[id]) : undefined;
                    if (type && component.canAddEnchantment({type, level}))
                        component.addEnchantment({type, level});
                }
                // V2/V3 kept only the flag. Restore its visual effect when the original enchantment is unavailable.
                if (component.getEnchantments().length === 0) {
                    for (const id of ["unbreaking", "protection", "sharpness", "power", "mending"]) {
                        const type = EnchantmentTypes.get(id);
                        if (type && component.canAddEnchantment({type, level: 1})) {
                            component.addEnchantment({type, level: 1});
                            break;
                        }
                    }
                }
            }
        }
        return stack;
    } catch {
        missing.add(name);
        return undefined;
    }
}

function spawn(pose) {
    const [id, kind, , , type, location] = pose;
    const pos = point(location);
    const equipment = pose[10];
    let actor;
    if (kind === 2) {
        const item = itemStack(equipment[0]);
        if (!item) return undefined;
        actor = dimension.spawnItem(item, pos);
    } else if (kind === 0) {
        actor = spawnSimulatedPlayer({...pos, dimension}, actorPrefix + id.toString(36), GameMode.Creative);
    } else {
        const nativeType = type.includes(":") ? type : `minecraft:${type}`;
        if (!type) return undefined;
        actor = dimension.spawnEntity(nativeType, pos);
    }
    actor.addTag(actorTag);
    return actor;
}

function poseActors(poses, hidePov, listener) {
    const wanted = new Set();
    if (!hideActors) {
        for (const pose of poses) {
            const [id, kind, runtime, unique, , location, pitch, yaw, , sneak, equipment] = pose;
            if ((hidePov && id === 0) || distanceSquared(location, listener) > 80 ** 2) continue;
            wanted.add(id);
            try {
                let current = actors.get(id);
                const signature = JSON.stringify(equipment);
                if (current?.entity.isValid && kind === 2 && current.equipment !== signature)
                    current.entity.remove();
                if (!current?.entity.isValid) {
                    const entity = spawn(pose);
                    if (!entity) continue;
                    current = {entity, equipment: "", runtime, unique};
                    actors.set(id, current);
                }
                current.entity.teleport(point(location), {rotation: {x: pitch, y: yaw}});
                current.entity.clearVelocity();
                if (kind !== 2 && signature !== current.equipment) {
                    const component = current.entity.getComponent("minecraft:equippable");
                    if (component) {
                        for (let i = 0; i < slots.length; ++i) component.setEquipment(slots[i], itemStack(equipment[i]));
                    }
                    current.equipment = signature;
                }
                if (kind !== 2) current.entity.isSneaking = !!sneak;
            } catch {
                // Spawn and equipment APIs can reject types from packs that aren't loaded in this world.
            }
        }
    }
    for (const [id, actor] of actors) {
        if (wanted.has(id)) continue;
        if (actor.entity.isValid) {
            if (typeof actor.entity.disconnect === "function") actor.entity.disconnect();
            else actor.entity.remove();
        }
        actors.delete(id);
    }
}

function effects(time) {
    while (animationCursor < clip.animations.length && clip.animations[animationCursor][0] <= time) {
        const [, targets, animation, nextState, stopExpression, controller, blendOutTime] = clip.animations[animationCursor++];
        for (const actor of actors.values()) {
            if (!actor.entity.isValid || !targets.includes(actor.runtime)) continue;
            try {
                actor.entity.playAnimation(animation, {
                    nextState: nextState || undefined, stopExpression: stopExpression || undefined,
                    controller: controller || undefined, blendOutTime,
                });
            } catch {
                missing.add(animation);
            }
        }
    }
    while (soundCursor < clip.sounds.length && clip.sounds[soundCursor][0] <= time) {
        const [, action, name, location, volume, pitch, all, music] = clip.sounds[soundCursor++];
        for (const {player} of observers.values()) {
            try {
                if (!action) player.playSound(name, {location: point(location), volume, pitch});
                else if (all) player.runCommand("stopsound @s");
                else if (/^[a-zA-Z0-9._:-]+$/.test(name)) player.runCommand(`stopsound @s ${name}`);
                else if (music) player.runCommand("music stop");
            } catch {
                missing.add(name);
            }
        }
    }
    while (particleCursor < clip.particles.length && clip.particles[particleCursor][0] <= time) {
        const [, name, location, unique] = clip.particles[particleCursor++];
        try {
            const actor = unique === "-1" ? undefined : [...actors.values()].find(value => value.unique === unique);
            dimension.spawnParticle(name, actor?.entity.isValid ? actor.entity.location : point(location));
        } catch {
            missing.add(name);
        }
    }
}

function stopSounds() {
    for (const {player} of observers.values()) {
        if (player.isValid) player.runCommand("stopsound @s");
    }
}

function seek(time) {
    stopSounds();
    playhead = Math.max(start, Math.min(end, time));
    soundCursor = bounds(clip.sounds, playhead - 1);
    particleCursor = bounds(clip.particles, playhead - 1);
    animationCursor = bounds(clip.animations, playhead - 1);
}

function setView(observer, camera) {
    const {player} = observer;
    if (cameraMode === 2) return;
    const [location, pitch, yaw, fov] = camera;
    const chunk = [Math.floor(location[0] / 16), Math.floor(location[2] / 16)].join(",");
    if (observer.chunk !== chunk) {
        player.teleport(point(location), {dimension, checkForBlocks: false});
        observer.chunk = chunk;
    }
    player.camera.setCamera("minecraft:free", {location: point(location), rotation: {x: pitch, y: yaw}});
    if (observer.fov !== fov) {
        player.camera.setFov?.({fov});
        observer.fov = fov;
    }
}

function tick() {
    if (!active) return;
    const lead = observers.values().next().value?.player;
    if (!lead?.isValid) return;
    const time = playhead;
    const {camera, poses} = sample(time);
    const listener = cameraMode === 2 ? arrayPoint(lead.location) : camera[0];
    for (const observer of observers.values()) setView(observer, camera);
    terrainAround(listener);
    if (!loadChunks(listener) || !stageTerrain(time)) {
        status("Loading replay terrain…");
        return;
    }
    poseActors(poses, cameraMode === 1 || (cameraMode === 0 && clip.hideLocal), listener);
    if (playing) {
        effects(time);
        playhead = Math.min(end, time + 50 * clip.speed);
        if (time === end) {
            playing = false;
            stopSounds();
        }
    }
    const progress = (time / 1000).toFixed(2);
    const assets = missing.size ? `  ·  ${missing.size} unavailable assets` : "";
    status(`${playing ? "Playing" : "Paused"}  ${progress}s  ·  Jump play/pause  ·  Sneak controls${assets}`);
}

async function controls(player) {
    if (formOpen) return;
    formOpen = true;
    const wasPlaying = playing;
    playing = false;
    if (wasPlaying) stopSounds();
    try {
        const form = new ModalFormData().title(clip.title)
            .slider("Playhead (s)", start / 1000, end / 1000, {valueStep: 0.05, defaultValue: playhead / 1000})
            .dropdown("Camera", ["Saved camera", "Original POV", "Free spectator"], {defaultValueIndex: cameraMode})
            .toggle("Hide actors", {defaultValue: hideActors})
            .toggle("Play", {defaultValue: wasPlaying});
        const result = await form.show(player);
        if (result.canceled || !result.formValues) {
            playing = wasPlaying;
            return;
        }
        const [seconds, mode, hide, play] = result.formValues;
        if (cameraMode !== mode) {
            for (const observer of observers.values()) {
                observer.player.camera.clear();
                observer.chunk = undefined;
                observer.fov = undefined;
            }
        }
        cameraMode = mode;
        hideActors = hide;
        seek(seconds * 1000);
        playing = play;
    } catch {
        playing = wasPlaying;
    } finally {
        formOpen = false;
    }
}

function join(player) {
    if (!active || player.name.startsWith(actorPrefix) || observers.has(player.id)) return;
    player.setGameMode(GameMode.Spectator);
    observers.set(player.id, {player, chunk: undefined});
    lastStatus = "";
}

world.afterEvents.worldLoad.subscribe(() => {
    dimension = world.getDimension("overworld");
    world.gameRules.doMobSpawning = false;
    world.gameRules.doDaylightCycle = false;
    world.gameRules.doWeatherCycle = false;
    world.gameRules.mobGriefing = false;
    world.gameRules.randomTickSpeed = 0;
    indexTerrain();
    active = true;
    seek(start);
    for (const player of world.getAllPlayers()) join(player);
});

world.afterEvents.playerSpawn.subscribe(({player}) => join(player));

world.afterEvents.playerLeave.subscribe(({playerId}) => {
    if (!observers.delete(playerId)) return;
    if (!observers.size) {
        playing = false;
        world.tickingAreaManager.removeAllTickingAreas();
        chunkAnchor = "";
        requestedAnchor = "";
    }
});

world.afterEvents.entityLoad.subscribe(({entity}) => {
    if (entity.typeId !== "minecraft:player" && entity.hasTag(actorTag) &&
        ![...actors.values()].some(value => value.entity.id === entity.id)) {
        entity.remove();
    }
});

world.afterEvents.playerButtonInput.subscribe(({player, button, newButtonState}) => {
    if (!active || !observers.has(player.id) || newButtonState !== ButtonState.Pressed || formOpen) return;
    if (button === InputButton.Sneak) system.run(() => void controls(player));
    if (button === InputButton.Jump && cameraMode !== 2) {
        if (!playing && playhead >= end) seek(start);
        playing = !playing;
        if (!playing) stopSounds();
    }
});

system.runInterval(tick, 1);
)bedrock";
