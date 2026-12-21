import { packager } from '@electron/packager';
import { mkdtemp, cp, rm, mkdir, writeFile, readFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';
import { build } from 'esbuild';
const require = createRequire(import.meta.url);

const source = path.dirname(fileURLToPath(import.meta.url));
const pkg = JSON.parse(await readFile(path.join(source, 'package.json'), 'utf8'));
const dir = await mkdtemp(path.join(tmpdir(), 'riden-build-'));
try {
  for (const file of ['main.cjs', 'preload.cjs', 'network.cjs', 'settings.cjs', 'demo.cjs', 'recording.cjs', 'profiles.cjs', 'icon.png', 'installer.cjs', 'installer.html', 'installer-preload.cjs', 'device.cjs', 'releases.cjs'])
    await cp(path.join(source, file), path.join(dir, file));
  await cp(path.join(source, '../profiles/library.js'), path.join(dir, 'library.js'));
  await mkdir(path.join(dir, 'web'));
  await writeFile(path.join(dir, 'web/index.html'), require('../web/bundle.cjs').renderWeb(), 'utf8');
  await writeFile(path.join(dir, 'wizard.js'), await require('./bundle-installer.cjs')());
  await build({ absWorkingDir: source, entryPoints: ['discovery.cjs'], outfile: path.join(dir, 'discovery.cjs'),
    bundle: true, platform: 'node', format: 'cjs', external: ['./network.cjs'], legalComments: 'inline' });
  const { name, version, main, productName, description } = pkg;
  await writeFile(path.join(dir, 'package.json'), JSON.stringify({ name, version, main, productName, description }));
  const platform = process.argv[2] || process.platform;
  const arch = process.argv[3] || process.arch;
  const outputs = await packager({
    dir, name: productName, executableName: 'ridenlink', appBundleId: 'org.ridenlink.desktop',
    platform, arch, electronVersion: pkg.devDependencies.electron,
    icon: path.join(source, 'icon'), out: path.join(source, 'dist', version), overwrite: true, prune: false, asar: true,
  });
  const notices = require('./third-party.cjs')();
  for (const output of outputs) await writeFile(path.join(output, 'THIRD-PARTY-NOTICES.txt'), notices);
  console.log(outputs);
} finally { await rm(dir, { recursive: true, force: true }); }
