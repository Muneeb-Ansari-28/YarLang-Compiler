// UI Controller, State Coordinator, and Diagnostics Engine for YaarLang Workbench
document.addEventListener('DOMContentLoaded', () => {
    const editor = document.getElementById('code-editor');
    const lineNumbers = document.getElementById('line-numbers');
    const sampleSelect = document.getElementById('sample-select');
    const btnRun = document.getElementById('btn-run');
    const btnReset = document.getElementById('btn-reset');
    const btnCopyCode = document.getElementById('btn-copy-code');
    const btnCopyOutput = document.getElementById('btn-copy-output');
    const stageList = document.getElementById('stage-list');
    const stageProgress = document.getElementById('stage-progress');
    const editorStats = document.getElementById('editor-stats');
    const compilationStatus = document.getElementById('compilation-status');
    const diagnosticTip = document.getElementById('diagnostic-tip');
    const matrixSearch = document.getElementById('matrix-search');
    const syntaxTable = document.getElementById('syntax-table');
    const toast = document.getElementById('toast');

    const runtime = new YaarLangRuntime();
    const STAGE_DELAY_MS = 520;
    let playbackToken = 0;
    let isPlaying = false;

    function setCompilationStatus(label, state) {
        if (!compilationStatus) return;
        compilationStatus.className = `status-badge ${state}`;
        const dot = document.createElement('span');
        dot.className = 'badge-dot-sm';
        compilationStatus.replaceChildren(dot, document.createTextNode(label));
    }

    function resetPipeline() {
        playbackToken++;
        isPlaying = false;
        stageList.replaceChildren();
        stageList.setAttribute('aria-busy', 'false');
        stageProgress.textContent = 'READY · 0/7';
        btnCopyOutput.disabled = true;
        btnRun.disabled = false;
        btnRun.querySelector('span').textContent = 'Chalao (Run)';
        btnRun.title = 'Compile and run code (Ctrl+Enter)';
        setCompilationStatus('Ready to compile', 'idle');
        diagnosticTip.textContent = 'Stages appear here in compiler order';
    }

    // -------------------------------------------------------------------------
    // 1. Toast Notification Helper
    // -------------------------------------------------------------------------
    let toastTimeout = null;
    function showToast(message) {
        if (!toast) return;
        toast.textContent = message;
        toast.classList.add('show');
        if (toastTimeout) clearTimeout(toastTimeout);
        toastTimeout = setTimeout(() => {
            toast.classList.remove('show');
        }, 2200);
    }

    // -------------------------------------------------------------------------
    // 2. Line Numbers & Cursor Position Tracker
    // -------------------------------------------------------------------------
    function updateLineNumbers() {
        const text = editor.value;
        const lines = text.split('\n').length;
        lineNumbers.innerHTML = Array.from({ length: lines }, (_, i) => i + 1).join('<br>');
        updateCursorStats();
    }

    function updateCursorStats() {
        const pos = editor.selectionStart;
        const text = editor.value.substring(0, pos);
        const lines = text.split('\n');
        const lineNum = lines.length;
        const colNum = lines[lines.length - 1].length + 1;
        if (editorStats) {
            editorStats.textContent = `Line ${lineNum}, Col ${colNum} • ${editor.value.length} chars`;
        }
    }

    editor.addEventListener('input', () => {
        updateLineNumbers();
        resetPipeline();
    });
    editor.addEventListener('keyup', updateCursorStats);
    editor.addEventListener('click', updateCursorStats);

    editor.addEventListener('scroll', () => {
        lineNumbers.scrollTop = editor.scrollTop;
    });

    // -------------------------------------------------------------------------
    // 3. Tab Key Support & Keyboard Shortcuts in Editor
    // -------------------------------------------------------------------------
    editor.addEventListener('keydown', (e) => {
        // Tab indentation (4 spaces)
        if (e.key === 'Tab') {
            e.preventDefault();
            const start = editor.selectionStart;
            const end = editor.selectionEnd;
            const indent = '    ';
            editor.value = editor.value.substring(0, start) + indent + editor.value.substring(end);
            editor.selectionStart = editor.selectionEnd = start + indent.length;
            updateLineNumbers();
            resetPipeline();
            return;
        }

        // Ctrl+Enter or Cmd+Enter to Run
        if ((e.ctrlKey || e.metaKey) && e.key === 'Enter') {
            e.preventDefault();
            executeCode();
        }
    });

    // -------------------------------------------------------------------------
    // 4. Sample Loader
    // -------------------------------------------------------------------------
    function loadSample(key) {
        if (typeof SAMPLES !== 'undefined' && SAMPLES[key]) {
            editor.value = SAMPLES[key];
            updateLineNumbers();
            resetPipeline();
        }
    }

    sampleSelect.addEventListener('change', (e) => {
        loadSample(e.target.value);
    });

    btnReset.addEventListener('click', () => {
        loadSample(sampleSelect.value);
        showToast("Code reset to original preset sample.");
    });

    // -------------------------------------------------------------------------
    // 5. Copy Actions
    // -------------------------------------------------------------------------
    btnCopyCode.addEventListener('click', () => {
        navigator.clipboard.writeText(editor.value).then(() => {
            showToast("Source code copied to clipboard!");
        }).catch(() => {
            showToast("Failed to copy source code.");
        });
    });

    btnCopyOutput.addEventListener('click', () => {
        const content = Array.from(stageList.querySelectorAll('.pipeline-stage')).map((stage) => {
            const title = stage.querySelector('.pipeline-stage-title').textContent;
            const output = stage.querySelector('.pipeline-stage-output').textContent;
            return `${title}\n${output}`;
        }).join('\n\n');
        navigator.clipboard.writeText(content).then(() => {
            showToast("Compiler stage output copied!");
        }).catch(() => {
            showToast("Failed to copy compiler stage output.");
        });
    });

    // -------------------------------------------------------------------------
    // 7. Compilation & Execution Pipeline
    // -------------------------------------------------------------------------
    function createStageRow(stage, index) {
        const row = document.createElement('article');
        row.className = 'pipeline-stage is-running';

        const rail = document.createElement('div');
        rail.className = 'pipeline-stage-rail';
        rail.setAttribute('aria-hidden', 'true');
        const number = document.createElement('span');
        number.className = 'pipeline-stage-number';
        number.textContent = String(index + 1).padStart(2, '0');
        const marker = document.createElement('span');
        marker.className = 'pipeline-stage-marker';
        rail.append(number, marker);

        const content = document.createElement('div');
        content.className = 'pipeline-stage-content';
        const heading = document.createElement('div');
        heading.className = 'pipeline-stage-heading';
        const title = document.createElement('h3');
        title.className = 'pipeline-stage-title';
        title.textContent = stage.title;
        const state = document.createElement('span');
        state.className = 'pipeline-stage-state';
        state.textContent = 'RUNNING';
        heading.append(title, state);

        const description = document.createElement('p');
        description.className = 'pipeline-stage-description';
        description.textContent = stage.description;
        const output = document.createElement('pre');
        output.className = 'pipeline-stage-output';
        output.textContent = 'Working through this stage...';
        content.append(heading, description, output);
        row.append(rail, content);
        stageList.append(row);
        stageList.scrollTop = stageList.scrollHeight;
        return { row, state, output };
    }

    function waitForStage() {
        const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
        return new Promise(resolve => setTimeout(resolve, reducedMotion ? 180 : STAGE_DELAY_MS));
    }

    async function executeCode() {
        if (isPlaying) return;
        const token = ++playbackToken;
        const startTime = performance.now();
        stageList.replaceChildren();
        stageList.setAttribute('aria-busy', 'true');
        btnRun.disabled = true;
        btnRun.querySelector('span').textContent = 'Compiling...';
        btnRun.title = 'Compiler stages are running';
        btnCopyOutput.disabled = true;
        isPlaying = true;
        setCompilationStatus('Running compiler stages', 'running');

        const iterator = runtime.compileStages(editor.value);
        const total = 7;
        let completed = 0;
        let compilation;
        const activeRows = new Map();
        stageProgress.textContent = `RUNNING 0/${total}`;

        while (token === playbackToken) {
            const step = iterator.next();
            if (step.done) {
                compilation = step.value;
                break;
            }

            const stage = step.value;
            if (stage.state === 'running') {
                activeRows.set(stage.id, createStageRow(stage, completed));
                stageProgress.textContent = `RUNNING ${completed}/${total}`;
                diagnosticTip.textContent = `Working: ${stage.title}`;
                await waitForStage();
                if (token !== playbackToken) return;
                continue;
            }

            const row = activeRows.get(stage.id);
            if (!row) continue;
            const failed = stage.state === 'error';
            row.row.classList.remove('is-running');
            row.row.classList.add(failed ? 'is-error' : 'is-complete');
            row.state.textContent = failed ? 'STOPPED' : 'COMPLETE';
            row.output.textContent = stage.output || '[No stage output]';
            activeRows.delete(stage.id);
            completed++;
            stageProgress.textContent = `${failed ? 'FAILED' : 'RUNNING'} ${completed}/${total}`;
            btnCopyOutput.disabled = false;
            stageList.scrollTop = stageList.scrollHeight;
        }

        if (token !== playbackToken) return;
        isPlaying = false;
        stageList.setAttribute('aria-busy', 'false');
        btnRun.disabled = false;
        btnRun.querySelector('span').textContent = 'Chalao (Run)';
        btnRun.title = 'Compile and run code (Ctrl+Enter)';

        const failed = !compilation || !compilation.success;
        if (failed) {
            stageProgress.textContent = `FAILED ${completed}/${total}`;
            setCompilationStatus('Compilation stopped', 'error');
            const failedStage = stageList.querySelector('.pipeline-stage.is-error .pipeline-stage-title');
            diagnosticTip.textContent = failedStage
                ? `Stopped during ${failedStage.textContent}`
                : (compilation?.error || 'Check the source and try again.');
        } else {
            const duration = Math.round(performance.now() - startTime);
            stageProgress.textContent = `COMPLETE ${completed}/${total}`;
            setCompilationStatus('Compilation complete', 'success');
            diagnosticTip.textContent = `All stages finished in ${duration} ms`;
        }
    }

    btnRun.addEventListener('click', executeCode);

    // -------------------------------------------------------------------------
    // 8. Language Matrix Live Search Filter
    // -------------------------------------------------------------------------
    if (matrixSearch && syntaxTable) {
        matrixSearch.addEventListener('input', (e) => {
            const query = e.target.value.toLowerCase().trim();
            const rows = syntaxTable.querySelectorAll('tbody tr');

            rows.forEach(row => {
                const text = row.textContent.toLowerCase();
                if (!query || text.includes(query)) {
                    row.style.display = '';
                } else {
                    row.style.display = 'none';
                }
            });
        });
    }

    // -------------------------------------------------------------------------
    // 9. Initial Load
    // -------------------------------------------------------------------------
    loadSample('fibonacci');
});
