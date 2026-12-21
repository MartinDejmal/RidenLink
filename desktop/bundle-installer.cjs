'use strict';
const { build } = require('esbuild');
module.exports = async function bundle() {
  const result = await build({
    absWorkingDir: __dirname, entryPoints: ['wizard.mjs'], bundle: true,
    format: 'iife', platform: 'browser', write: false, minify: true,
    legalComments: 'inline',
  });
  return result.outputFiles[0].text;
};
