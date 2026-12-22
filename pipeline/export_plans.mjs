// Write the browser game's own city plans to Saved/plans, for the TBS.Seeds test to compare with.
//   node pipeline/export_plans.mjs [path to tbs-threejs]
import { mkdirSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const repo = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const game = resolve(process.argv[2] ?? join(repo, "../tbs-threejs"));
const load = name => import(pathToFileURL(join(game, name)));
const { cityPlan } = await load("city-plan.js");
const { nameSites } = await load("lots.js");
const { design } = await load("structure.js");

// Odd spellings first: blanks, accents typed two ways, other scripts, emoji, and text longer than the limit.
const seeds = ["classic", "", "   ", "\u00a0\ufeffclassic\u2003", "Classic", "delta-23", "  Harbor #3 ", "Harbor #4", "123", "0123", "caf\u00e9", "cafe\u0301",
  "\u1112\u1161\u11ab\u1100\u1173\u11af", "\u6771\u4eac \u65b0\u5bbf", "\u041c\u043e\u0441\u043a\u0432\u0430", "\u{1f306}\u{1f3d9}\ufe0f night", "\u212b ngstr\u00f6m", "a".repeat(60), "x".repeat(47) + " tail",
  "y".repeat(47) + "\u{1f306}", "tab\tinside", "seed/with/slashes", "%20 & ?seed=", "\u0344 mark"];
for (let i = 0; i < 180; i++) seeds.push("test/" + i);

const folder = join(repo, "Saved/plans");
rmSync(folder, { recursive: true, force: true });
mkdirSync(folder, { recursive: true });
let lines = 0;
seeds.forEach((seed, index) => {
  const plan = cityPlan(seed), sites = [];
  for (const tile of plan.tiles) for (const lot of tile.lots) {
    const site = { ...design(lot.x, lot.z, lot.type, lot.w, lot.d, tile.salt), ...lot };
    lot.site = site;
    sites.push(site);
  }
  nameSites(sites);
  const out = [["S", plan.seed.toWellFormed(), plan.roads.x, plan.roads.z]];
  for (const b of plan.blocks) out.push(["B", b.x, b.z, b.w, b.d]);
  for (const t of plan.tiles) {
    out.push(["T", t.x, t.z, t.salt, t.label, t.land ?? ""]);
    for (const { site: s } of t.lots)
      out.push(["L", s.x, s.z, s.w, s.d, s.a, s.b, s.type, s.seed, s.shape, s.levels.length, s.rects.map(r => r.join()).join(";"), s.name]);
  }
  lines += out.length;
  writeFileSync(join(folder, index + ".txt"), "\ufeff" + out.map(row => row.join("|")).join("\n") + "\n", "utf8");
});
writeFileSync(join(folder, "seeds.txt"), seeds.map(s => Array.from({ length: s.length }, (_, i) => s.charCodeAt(i)).join(" ")).join("\n"));
console.log(`${seeds.length} plans, ${lines} lines`);
