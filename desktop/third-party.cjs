'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { buildSync } = require('esbuild');

function bundledPackages() {
  const { metafile } = buildSync({
    absWorkingDir: __dirname, entryPoints: ['wizard.mjs'], bundle: true,
    format: 'iife', platform: 'browser', write: false, minify: true,
    legalComments: 'inline', metafile: true,
  });
  const directories = new Set();
  const discovery = buildSync({
    absWorkingDir: __dirname, entryPoints: ['discovery.cjs'], bundle: true,
    format: 'cjs', platform: 'node', external: ['./network.cjs'], write: false,
    legalComments: 'inline', metafile: true,
  });
  for (const output of [...Object.values(metafile.outputs), ...Object.values(discovery.metafile.outputs)]) {
    for (const [file, input] of Object.entries(output.inputs)) {
      if (!input.bytesInOutput) continue;
      const parts = file.split('/');
      const index = parts.lastIndexOf('node_modules');
      if (index < 0) continue;
      const segments = parts[index + 1].startsWith('@') ? 3 : 2;
      directories.add(path.join(__dirname, ...parts.slice(0, index + segments)));
    }
  }
  return [...directories].sort();
}

function packageNotices(directory) {
  const pkg = JSON.parse(fs.readFileSync(path.join(directory, 'package.json'), 'utf8'));
  const files = fs.readdirSync(directory).filter(name => /^(?:licen[cs]e|copying|notice)(?:[._-].*)?$/i.test(name));
  if (!files.length) throw new Error(`Missing license notice for bundled dependency ${pkg.name}`);
  const notices = files.sort().map(file => fs.readFileSync(path.join(directory, file), 'utf8').trim());
  if (pkg.name === 'pako') {
    // npm LICENSE contains MIT only. Preserve the additional Zlib notice from the source.
    const source = fs.readFileSync(path.join(directory, 'lib/zlib/deflate.js'), 'utf8');
    const notice = source.match(/^\/\/ \(C\)[\s\S]*?^\/\/ 3\. This notice[^\r\n]*/m)?.[0];
    if (!notice) throw new Error('Missing Pako Zlib notice');
    notices.push(notice.replace(/^\/\/ ?/gm, ''));
  }
  if (pkg.name === 'esptool-js') {
    const readme = fs.readFileSync(path.join(directory, 'README.md'), 'utf8');
    const notice = readme.match(/Copyright \(c\) [^\r\n]+?Co\. Ltd\./)?.[0];
    if (!notice) throw new Error('Missing Espressif copyright notice');
    notices.unshift(notice);
  }
  return `${pkg.name} ${pkg.version} (${pkg.license})\n${'='.repeat(64)}\n\n${notices.join('\n\n')}`;
}

module.exports = function thirdPartyNotices() {
  const notices = bundledPackages().map(packageNotices);
  return ['Third-party notices for RidenLink Desktop', ...notices].join('\n\n') + '\n';
};
