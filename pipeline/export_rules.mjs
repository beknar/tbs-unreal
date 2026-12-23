// Write the browser game's own rules to Saved/rules, for the TBS tests to compare with: the table of powers, and how stamina
// goes down and comes back.
//   node pipeline/export_rules.mjs [path to tbs-threejs]
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const repo = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const game = resolve(process.argv[2] ?? join(repo, "../tbs-threejs"));
const read = name => readFileSync(join(game, name), "utf8").replaceAll("\r\n", "\n");
const cut = (text, from, to) => {
  const a = text.indexOf(from), b = text.indexOf(to, a);
  if (a < 0 || b < 0) throw new Error("cannot find " + from);
  return text.slice(a, b);
};
// These files need a browser, so take only the parts that do not.
const tables = new Function("spells", cut(read("powers.js"), "const magic=", "const sphere=") + "return { mage: magic, martial, medic: medical }")(JSON.parse(read("spells.json")));
const Stamina = new Function(cut(read("combat.js"), "class Stamina", "\nconst attacks") + "return Stamina")();

const folder = join(repo, "Saved/rules");
mkdirSync(folder, { recursive: true });
const rows = Object.entries(tables).flatMap(([who, list]) => list.map(([name, kind, cost, wait, power, seconds, radius]) =>
  [who, name, kind, cost, wait ?? 0, power ?? 0, seconds ?? 0, radius ?? 0].join("|")));
writeFileSync(join(folder, "powers.txt"), "\ufeff" + rows.join("\n") + "\n", "utf8");
const s = new Stamina(), steps = [];
for (let i = 0; i < 1500; i++) {
  const run = i < 400 || (i > 460 && i < 520) || (i > 900 && i % 90 < 50);
  s.update(1 / 60, run);
  steps.push([Number(run), s.value.toFixed(3), Number(s.exhausted)].join("|"));
}
writeFileSync(join(folder, "stamina.txt"), steps.join("\n") + "\n");
console.log(`${rows.length} powers, ${steps.length} steps of stamina`);
