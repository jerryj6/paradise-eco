#!/usr/bin/env node
/**
 * Bundle Paradise Eco Web Studio + clean-room eco_payload.bin + GPL-3.0 flashapp.bin
 * into a single self-contained offline HTML file,
 * mirroring the zero-install convenience of Paramix Studio's single-file release.
 */
import './build_orbit.mjs';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(__dirname, '..');
const webDir = path.join(root, 'web');
const fwDir = path.join(root, 'firmware');
const distDir = path.join(root, 'dist');

const htmlRaw = fs.readFileSync(path.join(webDir, 'index.html'), 'utf8');
const pkgVersion = htmlRaw.match(/class="ver-pill">v([\d.]+(?:-[a-zA-Z0-9.-]+)?)</)?.[1];
if (!pkgVersion) throw new Error('Version badge missing from Web Studio.');
const cssRaw = fs.readFileSync(path.join(webDir, 'styles.css'), 'utf8');
const p8CompilerRaw = fs.readFileSync(path.join(webDir, 'p8-compiler.js'), 'utf8');
const engineRaw = fs.readFileSync(path.join(webDir, 'engine-web.js'), 'utf8');
const flashRaw = fs.readFileSync(path.join(webDir, 'flash-web.js'), 'utf8');
const appRaw = fs.readFileSync(path.join(webDir, 'app.js'), 'utf8');
const logoSvg = fs.readFileSync(path.join(webDir, 'assets', 'logo.svg'), 'utf8');
const ecoPayloadB64 = fs.readFileSync(path.join(fwDir, 'eco_payload.bin')).toString('base64');
const flashappB64 = fs.readFileSync(path.join(fwDir, 'flashapp.bin')).toString('base64');

const logoDataUri = 'data:image/svg+xml;base64,' + Buffer.from(logoSvg, 'utf8').toString('base64');

const engineInlined = fs.readFileSync(path.join(webDir, 'assets/gameplay.js'), 'utf8') + engineRaw.replace('__PARADISE_ECO_PAYLOAD_B64__', ecoPayloadB64);
const flashInlined = flashRaw.replace('__PARADISE_ECO_FLASHAPP_B64__', flashappB64);

let bundled = htmlRaw
  .replace(/<script src="\.\/assets\/p8-samples\.js(?:\?[^"]*)?"><\/script>/, () => '<script>' + fs.readFileSync(path.join(webDir, 'assets/p8-samples.js'), 'utf8') + '</script>')
  .replace(/<script src="\.\/assets\/gameplay\.js(?:\?[^"]*)?"><\/script>/, '')
  .replace(/href="\.\/assets\/logo\.svg"/g, `href="${logoDataUri}"`)
  .replace(/src="\.\/assets\/logo\.svg"/g, `src="${logoDataUri}"`)
  .replace(/<link rel="stylesheet" href="\.\/styles\.css(?:\?[^"]*)?">/, () => `<style>\n${cssRaw}\n</style>`)
  .replace(/<script src="\.\/p8-compiler\.js(?:\?[^"]*)?"><\/script>/, () => `<script>\n${p8CompilerRaw}\n</script>`)
  .replace(/<script src="\.\/engine-web\.js(?:\?[^"]*)?"><\/script>/, () => `<script>\n${engineInlined}\n</script>`)
  .replace(/<script src="\.\/flash-web\.js(?:\?[^"]*)?"><\/script>/, () => `<script>\n${flashInlined}\n</script>`)
  .replace(/<script src="\.\/app\.js(?:\?[^"]*)?"><\/script>/, () => `<script>\n${appRaw}\n</script>`);

fs.mkdirSync(distDir, { recursive: true });
export const outFile = path.join(distDir, `ParadiseEco-v${pkgVersion}.html`);
fs.writeFileSync(outFile, bundled, 'utf8');

// Also copy firmware bins to web/assets/ for GitHub Pages deployment
const assetsDir = path.join(webDir, 'assets');
fs.copyFileSync(path.join(fwDir, 'eco_payload.bin'), path.join(assetsDir, 'eco_payload.bin'));
fs.copyFileSync(path.join(fwDir, 'flashapp.bin'), path.join(assetsDir, 'flashapp.bin'));

console.log(`Built single-file offline bundle: ${outFile} (${(bundled.length / 1024).toFixed(1)} KB)`);
