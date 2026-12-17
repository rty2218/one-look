// SPDX-License-Identifier: GPL-2.0-or-later
// Executed inside the isolated print page, without access to Node.js.
export async function layout() {
    const main = document.querySelector('main');
    const errors = [];
    function fallback(el, source, reason) {
        el.textContent = source;
        el.classList.add('unrendered');
        errors.push(String(reason).slice(0, 180));
    }
    for (const details of main.querySelectorAll('details')) details.open = true;
    for (const toc of main.querySelectorAll('p.toc')) {
        const nav = document.createElement('nav');
        for (const heading of main.querySelectorAll('h1,h2,h3,h4,h5,h6')) {
            const a = document.createElement('a');
            a.textContent = heading.textContent;
            a.href = '#' + heading.id;
            a.style.paddingLeft = (Number(heading.tagName[1]) - 1) * 1.15 + 'em';
            nav.appendChild(a);
        }
        toc.replaceWith(nav);
    }
    for (const block of main.querySelectorAll('blockquote')) {
        const p = block.firstElementChild;
        const callout = p?.textContent.match(/^\[!(NOTE|IMPORTANT|TIP|WARNING|CAUTION)\]/i);
        if (callout && p.firstChild.nodeType === Node.TEXT_NODE) {
            const label = document.createElement('strong');
            label.textContent = callout[1];
            p.firstChild.textContent = p.firstChild.textContent.slice(callout[0].length);
            p.prepend(label);
            block.dataset.alert = callout[1].toLowerCase();
        }
    }
    for (const img of main.querySelectorAll('img')) {
        img.loading = 'eager';
        try { await img.decode(); } catch {
            const alt = document.createElement('span');
            alt.className = 'missing';
            alt.textContent = '[图片：' + (img.alt || img.getAttribute('src')?.slice(0, 120) || '未加载') + ']';
            img.replaceWith(alt);
        }
    }
    const formulae = [...main.querySelectorAll('.tex')];
    for (const el of formulae) {
        const source = el.textContent;
        const display = el.classList.contains('display');
        try {
            const result = await MathJax.tex2svgPromise(source, { display, em: 16, ex: 8, containerWidth: main.clientWidth });
            if (!result.querySelector('svg') || result.querySelector('[data-mml-node="merror"],[data-mjx-error]')) {
                throw new Error(result.textContent || source);
            }
            el.replaceChildren(result);
        } catch (err) {
            fallback(el, source, err);
        }
    }
    const diagrams = [...main.querySelectorAll('figure.diagram')];
    if (window.mermaid) {
        mermaid.initialize({
            startOnLoad: false, securityLevel: 'strict', suppressErrorRendering: true,
            theme: 'base', htmlLabels: false, maxTextSize: 150000, maxEdges: 1500,
            fontFamily: 'Microsoft YaHei, Arial, sans-serif',
            themeVariables: { primaryColor: '#e9f2ff', primaryTextColor: '#152f54', primaryBorderColor: '#4975a8',
                lineColor: '#42617e', secondaryColor: '#daf3ec', tertiaryColor: '#fff1cc', fontSize: '16px' },
            flowchart: { htmlLabels: false, useMaxWidth: false, curve: 'basis' },
        });
    }
    let graphviz;
    for (const [index, el] of diagrams.entries()) {
        const source = el.textContent.trim();
        const id = 'chart' + index;
        el.replaceChildren();
        try {
            if (['dot', 'graphviz'].includes(el.dataset.kind)) {
                graphviz ??= await Viz.instance();
                el.appendChild(graphviz.renderSVGElement(source));
            } else if (/^flow(chart)?$/.test(el.dataset.kind) && !/^(flowchart|graph)\s/.test(source)) {
                el.id = id;
                window.flowchart.parse(source).drawSVG(id, { 'font-size': 15, 'line-width': 1.6, 'line-color': '#446282',
                    'element-color': '#446282', 'font-color': '#142f50', fill: '#eef5fc', 'font-family': 'Microsoft YaHei, Arial' });
                const svg = el.querySelector('svg');
                const box = svg.getBBox();
                svg.setAttribute('viewBox', [box.x - 8, box.y - 8, box.width + 16, box.height + 16].join(' '));
            } else {
                let code = source;
                if (el.dataset.kind.startsWith('sequence') && !/^sequenceDiagram\b/.test(code)) {
                    code = 'sequenceDiagram\n' + code.replace(/^Title:\s*/gim, 'title ');
                }
                const result = await mermaid.render(id, code);
                el.innerHTML = result.svg;
            }
            const svg = el.querySelector('svg');
            const vb = svg?.viewBox.baseVal;
            if (!vb || !vb.width || !vb.height) throw new Error('Missing diagram bounds');
            const width = Math.min(el.clientWidth, vb.width, 925 * vb.width / vb.height);
            svg.style.cssText = `width:${width}px;height:${width * vb.height / vb.width}px;max-width:100%`;
            for (const a of svg.querySelectorAll('a')) {
                a.removeAttribute('href');
                a.removeAttribute('xlink:href');
            }
        } catch (err) {
            document.getElementById('d' + id)?.remove();
            fallback(el, source, err);
        }
    }
    await document.fonts.ready;
    // Fit unbreakable objects to the printable area; ordinary tables and code
    // blocks stay splittable so a long document is not reduced to tiny type.
    for (const el of main.querySelectorAll('.tex svg')) {
        const box = el.getBoundingClientRect();
        const container = el.closest('td,th,li,blockquote,p,main') || main;
        const scale = Math.min(1, (container.clientWidth - 12) / box.width, 915 / box.height);
        if (scale > 0 && scale < 1) {
            el.style.width = box.width * scale + 'px';
            el.style.height = box.height * scale + 'px';
        }
    }
    for (const el of main.querySelectorAll('table,pre')) {
        if (el.scrollWidth > el.parentElement.clientWidth + 1) {
            el.style.zoom = (el.parentElement.clientWidth - 2) / el.scrollWidth;
        }
        if (el.offsetHeight < 520) el.classList.add('compact');
    }
    await document.fonts.ready;
    return {
        errors, formulas: main.querySelectorAll('.tex mjx-container > svg').length, diagrams: main.querySelectorAll('figure.diagram svg').length,
        duplicateMath: [...main.querySelectorAll('mjx-assistive-mml')].some(el => el.getClientRects().length > 0),
        highlights: main.querySelectorAll('mark').length, tokens: main.querySelectorAll('pre code span').length,
        images: main.querySelectorAll('img').length, links: main.querySelectorAll('a[href]').length,
        unsafe: !!main.querySelector('script,[onerror],[onclick],iframe,object,embed,form'),
        overflow: [...main.querySelectorAll('svg,pre,table,img')].filter(el => el.getBoundingClientRect().right > main.getBoundingClientRect().right + 2).length,
    };
}
