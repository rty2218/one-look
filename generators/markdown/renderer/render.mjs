// SPDX-License-Identifier: GPL-2.0-or-later
import { readFile, realpath, stat } from 'node:fs/promises';
import { existsSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { randomBytes } from 'node:crypto';
import { chromium } from 'playwright-core';
import MarkdownIt from 'markdown-it';
import { tex } from '@mdit/plugin-tex';
import mark from 'markdown-it-mark';
import sub from 'markdown-it-sub';
import sup from 'markdown-it-sup';
import abbr from 'markdown-it-abbr';
import taskLists from 'markdown-it-task-lists';
import deflist from 'markdown-it-deflist';
import footnote from 'markdown-it-footnote';
import anchor from 'markdown-it-anchor';
import { full as emoji } from 'markdown-it-emoji';
import hljs from 'highlight.js';
import { layout } from './layout.mjs';

const root = import.meta.dirname;
const assets = path.join(root, 'node_modules');
const origin = 'https://okular.invalid';
const slug = s => s.trim().toLowerCase().replace(/[^\p{L}\p{N}\s_-]/gu, '').replace(/\s+/g, '-') || 'section';
const md = new MarkdownIt({ html: true, linkify: true, breaks: true, maxNesting: 100 });
const escape = md.utils.escapeHtml;
function math(input, display) {
    const tag = display ? 'div' : 'span';
    return `<${tag} class="tex ${display ? 'display' : 'inline'}">${escape(input.trim())}</${tag}>`;
}
md.use(tex, { delimiters: 'all', mathFence: true, render: math })
    .use(mark).use(sub).use(sup).use(footnote).use(deflist).use(abbr).use(taskLists).use(emoji)
    .use(anchor, { slugify: slug, tabIndex: false, getTokensText: tokens => tokens.map(t => t.content).join('') });

const diagrams = new Set(['mermaid', 'flow', 'flowchart', 'sequence', 'sequence-diagram', 'dot', 'graphviz']);
// Some notes use display delimiters within a paragraph or a table cell.
md.inline.ruler.before('math_inline_bracket', 'embedded_display', (state, silent) => {
    const open = state.src.slice(state.pos, state.pos + 2);
    if (open !== '$$' && open !== '\\[') return false;
    const close = open === '$$' ? '$$' : '\\]';
    const end = state.src.indexOf(close, state.pos + 2);
    if (end <= state.pos + 2 || end + 2 > state.posMax) return false;
    if (!silent) {
        const token = state.push('math_inline', 'math', 0);
        token.content = '\\displaystyle ' + state.src.slice(state.pos + 2, end);
    }
    state.pos = end + 2;
    return true;
});
md.renderer.rules.fence = (tokens, i) => {
    const { info, content } = tokens[i];
    const language = info.trim().split(/\s+/)[0].toLowerCase();
    if (diagrams.has(language)) {
        return `<figure class="diagram" data-kind="${language}">${escape(content)}</figure>\n`;
    }
    if (['tex', 'latex', 'math'].includes(language)) return math(content, true);
    let code = escape(content);
    if (language && hljs.getLanguage(language)) {
        code = hljs.highlight(content, { language, ignoreIllegals: true }).value;
    }
    const label = language ? `<span class="language">${escape(language)}</span>` : '';
    return `<pre>${label}<code class="hljs">${code}</code></pre>\n`;
};

// Only treat a complete standalone environment as TeX. Fenced code stays literal.
md.block.ruler.before('paragraph', 'environment', (state, start, end, silent) => {
    const line = n => state.src.slice(state.bMarks[n] + state.tShift[n], state.eMarks[n]);
    const match = line(start).match(/^\\begin\{((?:align|alignat|equation|gather|multline|displaymath|cases|[pbvBV]?matrix|aligned|array)\*?)\}/);
    if (!match) return false;
    for (let n = start; n < end; n++) {
        if (!line(n).trimEnd().endsWith('\\end{' + match[1] + '}')) continue;
        if (silent) return true;
        const token = state.push('math_block', 'math', 0);
        token.content = state.getLines(start, n + 1, state.blkIndent, false);
        token.map = [start, n + 1];
        state.line = n + 1;
        return true;
    }
    return false;
}, { alt: ['paragraph', 'blockquote', 'list'] });
md.renderer.rules.math_block = (tokens, i) => math(tokens[i].content, true);
md.renderer.rules.paragraph_open = (tokens, i, options, env, self) => {
    if (/^\[toc\]$/i.test(tokens[i + 1]?.content?.trim())) return '<p class="toc">';
    return self.renderToken(tokens, i, options);
};

export function parse(source) {
    const body = source.replace(/^\uFEFF/, '').replace(/^---\r?\n(?=[\w.-]+:)[\s\S]*?\r?\n(?:---|\.\.\.)[ \t]*\r?\n/, '');
    return md.render(body);
}

function browserPath() {
    const bundled = process.platform === 'darwin'
        ? path.resolve(root, '../../Helpers/Chromium.app/Contents/MacOS/Chromium')
        : path.join(root, 'chromium', 'chrome.exe');
    if (existsSync(bundled)) return bundled;
    const dirs = [process.env['ProgramFiles(x86)'], process.env.ProgramFiles, process.env.LOCALAPPDATA].filter(Boolean);
    const browsers = dirs.flatMap(dir => ['Microsoft/Edge/Application/msedge.exe', 'Google/Chrome/Application/chrome.exe'].map(p => path.join(dir, p)));
    return [...browsers, '/usr/bin/chromium', '/usr/bin/google-chrome', '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'].find(p => existsSync(p));
}

const imageTypes = new Map(Object.entries({ '.png': 'image/png', '.webp': 'image/webp', '.gif': 'image/gif', '.jpg': 'image/jpeg',
    '.jpeg': 'image/jpeg', '.avif': 'image/avif', '.svg': 'image/svg+xml', '.bmp': 'image/bmp' }));
// Do not give browser content unrestricted file:// or network access.
export async function imageFile(directory, url) {
    const location = new URL(url);
    if (location.origin !== origin || !location.pathname.startsWith('/doc/')) return;
    const name = decodeURIComponent(location.pathname.slice(5));
    if (!name || name.includes('\\') || name.includes(':') || name.split('/').includes('..') || path.isAbsolute(name)) return;
    const type = imageTypes.get(path.extname(name).toLowerCase());
    if (!type) return;
    const file = await realpath(path.join(directory, name));
    const relative = path.relative(directory, file);
    if (relative.startsWith('..' + path.sep) || path.isAbsolute(relative) || !(await stat(file)).isFile()) return;
    return { path: file, contentType: type };
}

export async function render(filename, diagnostics = false) {
    const file = await realpath(filename);
    const html = parse(await readFile(file, 'utf8'));
    const style = await readFile(path.join(root, 'style.css'), 'utf8');
    const browser = await chromium.launch({ executablePath: browserPath(), headless: true, chromiumSandbox: true,
        args: ['--disable-background-networking', '--disable-extensions', '--no-first-run',
            '--no-proxy-server', '--host-resolver-rules=MAP * ~NOTFOUND'] });
    try {
        const page = await browser.newPage({ viewport: { width: 794, height: 1123 }, locale: 'zh-CN', serviceWorkers: 'block' });
        const nonce = randomBytes(20).toString('hex');
        const entry = origin + '/doc/index.html';
        await page.route('**/*', async route => {
            const request = route.request();
            if (request.url() === entry && request.resourceType() === 'document') {
                return route.fulfill({ contentType: 'text/html; charset=utf-8',
                    headers: { 'Content-Security-Policy': `default-src 'none'; script-src 'wasm-unsafe-eval' 'nonce-${nonce}'; img-src 'self' data:; style-src 'unsafe-inline'; font-src data:; base-uri 'none'; form-action 'none'` },
                    body: `<!doctype html><html lang="zh-CN"><meta charset="utf-8"><title>${escape(path.basename(file))}</title><style>${style}</style><body><main></main></body></html>` });
            }
            if (request.resourceType() === 'image') {
                const local = await imageFile(path.dirname(file), request.url()).catch(() => null);
                if (local) return route.fulfill(local);
            }
            return route.abort();
        });
        await page.goto(entry);
        await page.emulateMedia({ media: 'print' });
        async function script(source) {
            await page.evaluate(({ nonce, source }) => {
                const tag = document.createElement('script');
                tag.nonce = nonce;
                tag.textContent = source;
                document.head.appendChild(tag);
            }, { nonce, source });
        }
        const library = async name => script(await readFile(path.join(assets, name), 'utf8'));
        await library('dompurify/dist/purify.min.js');
        await page.evaluate(markup => {
            const main = document.querySelector('main');
            main.innerHTML = DOMPurify.sanitize(markup, {
                USE_PROFILES: { html: true },
                FORBID_TAGS: ['style','link','meta','base','form','button','video','audio','object','iframe','embed','template'],
                FORBID_ATTR: ['srcset','srcdoc','name','nonce','autofocus','formaction'],
            });
            for (const el of main.querySelectorAll('[style]')) {
                const align = el.style.textAlign;
                el.removeAttribute('style');
                if (['left','right','center'].includes(align)) el.style.textAlign = align;
            }
            for (const el of main.querySelectorAll('input')) {
                if (el.type === 'checkbox') el.disabled = true;
                else el.remove();
            }
            for (const link of main.querySelectorAll('a[href]')) {
                if (!/^(?:https?:|mailto:|#)/i.test(link.getAttribute('href'))) link.removeAttribute('href');
            }
        }, html);
        if (await page.locator('.tex').count()) {
            await page.evaluate(() => {
                window.MathJax = { startup: { typeset: false }, options: { enableMenu: false },
                    tex: { tags: 'ams', maxBuffer: 102400, maxMacros: 10000,
                        packages: { '[+]': ['physics'], '[-]': ['require','autoload','html','noerrors','noundefined'] } },
                    svg: { fontCache: 'local' } };
            });
            await library('mathjax/es5/tex-svg-full.js');
            await page.evaluate(() => window.MathJax.startup.promise.then(() => true));
        }
        if (await page.locator('.diagram').count()) {
            if (await page.locator('[data-kind="dot"],[data-kind="graphviz"]').count()) {
                await library('@viz-js/viz/dist/viz-global.js');
            }
            if (await page.locator('.diagram:not([data-kind="dot"],[data-kind="graphviz"])').count()) {
                await library('mermaid/dist/mermaid.min.js');
            }
            if (await page.locator('[data-kind="flow"],[data-kind="flowchart"]').count()) {
                const { build } = await import('esbuild');
                const bundle = await build({ entryPoints: [path.join(assets, 'flowchart.js/index.js')], bundle: true, write: false, minify: true });
                await script(bundle.outputFiles[0].text);
            }
        }
        const result = await page.evaluate(layout);
        const pdf = await page.pdf({ preferCSSPageSize: true, printBackground: true, outline: true, tagged: true });
        return diagnostics ? { pdf, ...result } : pdf;
    } finally {
        await browser.close();
    }
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    try {
        process.stdout.write(await render(process.argv[2]));
    } catch (error) {
        console.error(error.message);
        process.exitCode = 1;
    }
}
