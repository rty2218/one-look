// SPDX-License-Identifier: GPL-2.0-or-later
import assert from 'node:assert/strict';
import test from 'node:test';
import path from 'node:path';
import { tmpdir } from 'node:os';
import { mkdtemp, writeFile, rm, realpath } from 'node:fs/promises';
import { imageFile, parse, render } from './render.mjs';

const fence = (type, body) => '```' + type + '\n' + body + '\n```\n';
async function example(t, body, image) {
    const folder = await realpath(await mkdtemp(path.join(tmpdir(), 'okular-md-')));
    t.after(() => rm(folder, { recursive: true, force: true }));
    const file = path.join(folder, '行内公式 测试.md');
    await writeFile(file, body);
    if (image) await writeFile(path.join(folder, '图 1.svg'), '<svg xmlns="http://www.w3.org/2000/svg" width="30" height="30"><circle r="8" cx="10" cy="10"/></svg>');
    const result = await render(file, true);
    assert.equal(result.pdf.subarray(0, 5).toString(), '%PDF-');
    assert.equal(result.duplicateMath, false);
    assert.equal(result.overflow, 0);
    assert.equal(result.unsafe, false);
    return result;
}

test('math delimiters, code isolation, literal prices and escaped HTML', () => {
    const html = parse('\uFEFF---\ntitle: Notes\n---\n# Notes\n\n中文$x^2$和\\(y\\)，行内 $$a+b$$ 与 \\[z\\]。\n\n`$literal$` and $5 or $10\n\n'
        + fence('txt', '<script>$x$</script>') + '\n==重点== H~2~O 2^10^ ~~old~~');
    assert.equal(html.match(/class="tex inline"/g).length, 4);
    assert.match(html, /<code>\$literal\$<\/code>/);
    assert.match(html, /&lt;script&gt;/);
    assert.match(html, /<mark>重点<\/mark>/);
    assert.match(html, /<sub>2<\/sub>/);
    assert.match(html, /<sup>10<\/sup>/);
    assert.doesNotMatch(html, /title: Notes/);
});

test('advanced math, diagram dialects, local images and safe HTML', async t => {
    const input = [
        '# 预览\n\n[TOC]\n\n## 计算',
        '==重要== $\\ce{H2O}$ 和 $\\dv{x}{t}$',
        '\\begin{align}\nx&=1\\\\\ny&=2\n\\end{align}',
        '$$\\int_0^1 x^2\\,dx = \\frac13$$',
        fence('math', '\\begin{bmatrix}1&2\\\\3&4\\end{bmatrix}'),
        fence('python', 'def add(a, b):\n    return a + b'),
        fence('mermaid', 'flowchart LR\nA[起点] --> B{判断}\nB -->|通过| C[结束]'),
        fence('sequence', 'A->B: Message\nB-->A: Reply'),
        fence('flow', 'st=>start: Start\ne=>end: End\nst->e'),
        fence('dot', 'digraph G { rankdir=LR; alpha -> beta; }'),
        fence('mermaid', 'pie title Demo\n"First" : 8\n"Second" : 5'),
        '![插图](<图 1.svg>) ![网络](https://example.org/missing.jpg)',
        '<img src="bad" onerror="document.body.remove()"><script>alert(42)</script>',
        '<iframe src="file:///private"></iframe>',
    ];
    const result = await example(t, input.join('\n\n'), true);
    assert.deepEqual(result.errors, []);
    assert.equal(result.formulas, 5);
    assert.equal(result.diagrams, 5);
    assert.equal(result.images, 1);
    assert.equal(result.highlights, 1);
    assert.ok(result.tokens > 0 && result.links >= 2);
});

test('malformed blocks preserve source without breaking subsequent content', async t => {
    const sample = ['$$\\unknownCommand{x}$$', fence('mermaid','not a valid diagram'), '正常 $x+y$', fence('mermaid','graph TD\nX-->Y')];
    const result = await example(t, sample.join('\n\n'));
    assert.equal(result.errors.length, 2);
    assert.equal(result.formulas, 1);
    assert.equal(result.diagrams, 1);
});

test('pagination and long unbreakable content', async t => {
    const rows = Array.from({ length: 130 }, (_, i) => '| ' + i + ' | 测试 ' + i + ' |').join('\n');
    const input = ['# 长文测试','$$' + 'x+'.repeat(120) + 'y$$',
        fence('mermaid', 'flowchart LR\n' + Array.from({length: 22}, (_, i) => 'A' + i).join('-->')),
        '| ID | 值 |\n|---|---|\n' + rows, fence('txt', 'x'.repeat(1500) + '\n' + 'line\n'.repeat(160)), 'END_MARKER'];
    const result = await example(t, input.join('\n\n'));
    assert.deepEqual(result.errors, []);
    assert.ok(result.pdf.toString('latin1').match(/\/Type\s*\/Page\b/g).length >= 5);
});

test('images cannot escape the document directory', async () => {
    for (const name of ['../secret.png','..%2fsecret.png','%2fetc/passwd.png','C:/file.png','file.txt','%5c%5chost/share.png']) {
        assert.equal(await imageFile(import.meta.dirname, 'https://okular.invalid/doc/' + name), undefined);
    }
});
