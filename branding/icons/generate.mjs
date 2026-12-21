#!/usr/bin/env node
// Writes Zirah's illustrated icons as SVG files, one folder per theme:
//   branding/icons/<theme>/<id>.svg      theme: frosted glass gel unix gray mono
// The drawings and the way each theme paints them live in FxIcon.dc.html, the
// icon component exported from the design canvas, so the desktop shows exactly
// what was designed. The image build renders them to PNG (mkosi.build.chroot).
// Run after changing FxIcon.dc.html:   node branding/icons/generate.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const source = fs.readFileSync(path.join(here, 'FxIcon.dc.html'), 'utf8');
const script = source.match(/<script type="text\/x-dc"[^>]*>([\s\S]*?)<\/script>/)[1];
const markup = source.split('<x-dc>')[1].split('</x-dc>')[0];
const svgTemplate = markup.slice(markup.indexOf('<svg'), markup.indexOf('</svg>') + '</svg>'.length);

class DCLogic { constructor(props) { this.props = props || {}; this.state = {}; } }
const Component = new Function('DCLogic', script + '\nreturn Component;')(DCLogic);

// {{ a.b }} → the value at that path (empty when missing)
const fill = (tpl, values) => tpl.replace(/\{\{\s*([\w.$]+)\s*\}\}/g, (_, p) => {
  const v = p.split('.').reduce((o, k) => (o == null ? undefined : o[k]), values);
  return v == null ? '' : String(v).replace(/&/g, '&amp;').replace(/"/g, '&quot;').replace(/</g, '&lt;');
});

const themes = { Frosted: 'frosted', Glass: 'glass', Gel: 'gel', 'Unix Classic': 'unix', 'Gray Classic': 'gray', Mono: 'mono' };
const ids = Object.keys(new Component({}).icons());
let count = 0;
for (const [theme, key] of Object.entries(themes)) {
  const dir = path.join(here, key);
  fs.mkdirSync(dir, { recursive: true });
  for (const id of ids) {
    const values = new Component({ theme, iconId: id, size: 128 }).renderVals();
    let svg = fill(svgTemplate, values)
      .replace('<svg ', '<svg xmlns="http://www.w3.org/2000/svg" ')
      .replace(/<path d=""[^>]*\/>\s*/g, '');            // unused layers
    fs.writeFileSync(path.join(dir, id + '.svg'), svg + '\n');
    ++count;
  }
}
console.log(`wrote ${count} icons (${ids.length} drawings × ${Object.keys(themes).length} themes)`);
