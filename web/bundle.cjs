const fs = require('node:fs');
const path = require('node:path');
function renderWeb() {
  const read = file => fs.readFileSync(path.resolve(__dirname, '..', file), 'utf8').replace(/\r\n/g, '\n');
  return read('web/index.html')
    .replace('/*@profiles-css*/', () => read('web/profiles.css'))
    .replace('<!--@profiles-html-->', () => read('web/profiles.html'))
    .replace('/*@settings-js*/', () => read('web/settings.js'))
    .replace('/*@profiles-js*/', () => ['profiles/library.js','web/profile-bridge.js','web/profiles.js'].map(read).join('\n'));
}
module.exports = {renderWeb};
