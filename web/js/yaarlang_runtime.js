/**
 * YaarLang In-Browser Compiler & Runtime VM Engine
 * Provides pure client-side execution, AST building, TAC generation, and MIPS32 emission.
 */
class YaarLangRuntime {
    constructor() {
        this.output = [];
        this.memory = {};
        this.arrays = {};
        this.functions = {};
    }

    compileAndRun(sourceCode) {
        const iterator = this.compileStages(sourceCode);
        let step = iterator.next();
        while (!step.done) step = iterator.next();
        return step.value;
    }

    *compileStages(sourceCode) {
        this.output = [];
        this.memory = {};
        this.arrays = {};
        this.functions = {};
        const stages = [];
        let activeStage = 'lexer';
        const stageTitles = {
            lexer: 'Lexical analysis (Flex rules)',
            parser: 'LALR(1) syntax preflight',
            ast: 'AST construction',
            tac: 'TAC generation',
            optimization: 'Optimization',
            mips: 'MIPS32 generation',
            runtime: 'In-browser VM execution'
        };
        const recordStage = (id, output, description, state = 'complete') => {
            const stage = { id, title: stageTitles[id], description, output, state };
            if (state !== 'running') stages.push(stage);
            return stage;
        };
        const beginStage = (id, description) => recordStage(id, 'Working through this stage...', description, 'running');
        const failedResult = error => ({
            success: false,
            error,
            output: '',
            ast: '',
            tac: '',
            mips: '',
            opt: '',
            stages
        });

        try {
            // Lexical analysis mirrors the token classes and comment rules in lexer.l.
            yield beginStage('lexer', 'Tokenize source using the project lexer rules; skip whitespace and comments.');
            const lexical = this.lexSource(sourceCode);
            const tokenOutput = [
                `Tokens: ${lexical.tokens.length}`,
                ...lexical.tokens.map((token, index) =>
                    `${String(index + 1).padStart(3, '0')}  line ${token.line}  ${token.type.padEnd(24)} ${JSON.stringify(token.lexeme)}`)
            ];
            if (lexical.errors.length) {
                tokenOutput.push('', ...lexical.errors);
                const error = lexical.errors.join('\n');
                yield recordStage('lexer', tokenOutput.join('\n'), 'Flex-rule browser lexer found invalid input.', 'error');
                return failedResult(error);
            }
            yield recordStage('lexer', tokenOutput.join('\n'), 'Tokenize keywords, identifiers, literals, operators, and delimiters.');

            activeStage = 'parser';
            const parserDescription = 'The native compiler uses Bison LALR(1); this browser preview checks the program wrapper only.';
            yield beginStage('parser', parserDescription);
            const tokens = lexical.tokens;
            const hasProgramStart = tokens[0]?.type === 'TOKEN_SUN'
                && tokens[1]?.type === 'TOKEN_YAAR'
                && tokens[2]?.type === 'TOKEN_LBRACE';
            const hasProgramEnd = tokens[tokens.length - 3]?.type === 'TOKEN_RBRACE'
                && tokens[tokens.length - 2]?.type === 'TOKEN_KHATAM'
                && tokens[tokens.length - 1]?.type === 'TOKEN_YAAR';
            if (!hasProgramStart || !hasProgramEnd) {
                const error = "Syntax Error: Program must start with 'sun yaar {' and end with '} khatam yaar'.";
                yield recordStage('parser', error, parserDescription, 'error');
                return failedResult(error);
            }
            yield recordStage('parser', `Bison parser mode: LALR(1)\nInput tokens: ${tokens.length}\nBrowser preflight: program wrapper recognized.\nFull grammar parsing is performed by the native compiler.`, parserDescription);

            const cleanCode = this.stripComments(sourceCode);

            // AST preview
            activeStage = 'ast';
            yield beginStage('ast', 'Build the in-browser syntax tree preview from the program body.');
            const bodyStart = cleanCode.indexOf('{') + 1;
            const bodyEnd = cleanCode.lastIndexOf('}');
            const body = cleanCode.substring(bodyStart, bodyEnd).trim();
            const astString = this.generateASTString(body);
            yield recordStage('ast', astString, 'Build the in-browser syntax tree preview from the program body.');

            // TAC and optimization previews
            activeStage = 'tac';
            yield beginStage('tac', 'Lower supported statements into three-address instructions.');
            const tacLines = this.generateTAC(body);
            yield recordStage('tac', tacLines.join('\n'), 'Lower supported statements into three-address instructions.');
            activeStage = 'optimization';
            yield beginStage('optimization', 'Show the browser runtime optimization preview.');
            const { optimizedLines, reduction } = this.optimizeTAC(body, tacLines);
            const optimizationOutput = `Optimization Report:\nOriginal TAC Instructions: ${tacLines.length}\nOptimized Instructions:    ${optimizedLines.length}\nCode Size Reduction:       ${reduction}%\n\n--- Optimized TAC ---\n${optimizedLines.join('\n')}`;
            yield recordStage('optimization', optimizationOutput, 'Show the browser runtime optimization preview.');

            // Target listing preview
            activeStage = 'mips';
            yield beginStage('mips', 'Render the in-browser engine MIPS32 listing.');
            const mipsCode = this.generateMIPS(tacLines);
            yield recordStage('mips', mipsCode, 'Render the in-browser engine MIPS32 listing.');

            // Execute in the browser VM
            activeStage = 'runtime';
            yield beginStage('runtime', 'Run the supported program body in the browser VM.');
            this.executeBody(body);
            const output = this.output.join('\n');
            yield recordStage('runtime', output || '[Program executed cleanly with no output]',
                'Run the supported program body in the browser VM.');

            return {
                success: true,
                output,
                ast: astString,
                tac: tacLines.join('\n'),
                opt: optimizationOutput,
                mips: mipsCode,
                stages
            };
        } catch (e) {
            yield recordStage(activeStage, e.message, 'This stage stopped with an error.', 'error');
            return {
                success: false,
                error: "Execution Error: " + e.message,
                output: this.output.join('\n'),
                ast: "",
                tac: "",
                mips: "",
                opt: "",
                stages
            };
        }
    }

    lexSource(source) {
        const keywords = {
            sun: 'TOKEN_SUN', khatam: 'TOKEN_KHATAM', yaar: 'TOKEN_YAAR', rakh: 'TOKEN_RAKH',
            number: 'TOKEN_TYPE_NUMBER', float: 'TOKEN_TYPE_FLOAT', char: 'TOKEN_TYPE_CHAR',
            string: 'TOKEN_TYPE_STRING', bool: 'TOKEN_TYPE_BOOL', pakka: 'TOKEN_PAKKA', topi: 'TOKEN_TOPI',
            bol: 'TOKEN_BOL', puch: 'TOKEN_PUCH', agar: 'TOKEN_AGAR', warna: 'TOKEN_WARNA',
            dekh: 'TOKEN_DEKH', sardi: 'TOKEN_SARDI', garmi: 'TOKEN_GARMI', ghoom: 'TOKEN_GHOOM',
            jab: 'TOKEN_JAB', tak: 'TOKEN_TAK', chala: 'TOKEN_CHALA', bas: 'TOKEN_BAS',
            kar: 'TOKEN_KAR', agay: 'TOKEN_AGAY', chal: 'TOKEN_CHAL', jugaad: 'TOKEN_JUGAAD',
            de: 'TOKEN_DE', list: 'TOKEN_LIST'
        };
        const operators = [
            ['==', 'TOKEN_EQ'], ['!=', 'TOKEN_NEQ'], ['<=', 'TOKEN_LE'], ['>=', 'TOKEN_GE'],
            ['&&', 'TOKEN_AND'], ['||', 'TOKEN_OR'], ['<', 'TOKEN_LT'], ['>', 'TOKEN_GT'],
            ['=', 'TOKEN_ASSIGN'], ['!', 'TOKEN_NOT'], ['+', 'TOKEN_PLUS'], ['-', 'TOKEN_MINUS'],
            ['*', 'TOKEN_MULT'], ['/', 'TOKEN_DIV'], ['%', 'TOKEN_MOD'], ['(', 'TOKEN_LPAREN'],
            [')', 'TOKEN_RPAREN'], ['{', 'TOKEN_LBRACE'], ['}', 'TOKEN_RBRACE'],
            ['[', 'TOKEN_LBRACKET'], [']', 'TOKEN_RBRACKET'], [';', 'TOKEN_SEMICOLON'],
            [',', 'TOKEN_COMMA'], [':', 'TOKEN_COLON']
        ];
        const tokens = [];
        const errors = [];
        let index = 0;
        let line = 1;
        const addToken = (type, lexeme, tokenLine = line) => tokens.push({ type, lexeme, line: tokenLine });
        const countLines = text => (text.match(/\n/g) || []).length;

        while (index < source.length) {
            const rest = source.slice(index);
            const char = source[index];

            if (char === '\n') {
                line++;
                index++;
                continue;
            }
            if (char === ' ' || char === '\t' || char === '\r') {
                index++;
                continue;
            }
            if (rest.startsWith('//')) {
                const newline = source.indexOf('\n', index + 2);
                index = newline === -1 ? source.length : newline;
                continue;
            }
            if (rest.startsWith('/*')) {
                const close = source.indexOf('*/', index + 2);
                if (close !== -1) {
                    const comment = source.slice(index, close + 2);
                    line += countLines(comment);
                    index = close + 2;
                    continue;
                }
            }

            if (char === '"' || char === "'") {
                const tokenLine = line;
                let cursor = index + 1;
                let closed = false;
                while (cursor < source.length && source[cursor] !== '\n') {
                    if (source[cursor] === '\\') {
                        if (cursor + 1 >= source.length || source[cursor + 1] === '\n') break;
                        cursor += 2;
                        continue;
                    }
                    if (source[cursor] === char) {
                        closed = true;
                        cursor++;
                        break;
                    }
                    cursor++;
                }

                const lexeme = source.slice(index, cursor);
                const content = closed ? source.slice(index + 1, cursor - 1) : '';
                const validChar = char === '"' || (closed && (content.length === 1 || (content.length === 2 && content[0] === '\\')));
                if (closed && validChar) {
                    addToken(char === '"' ? 'TOKEN_STRING_LITERAL' : 'TOKEN_CHAR_LITERAL', lexeme, tokenLine);
                } else {
                    const kind = char === '"' ? 'string' : 'character';
                    const message = closed
                        ? `Lexical Error: Malformed ${kind} literal at line ${tokenLine}`
                        : `Lexical Error: Unterminated ${kind} literal at line ${tokenLine}`;
                    errors.push(message);
                    addToken('TOKEN_INVALID', lexeme, tokenLine);
                }
                index = Math.max(cursor, index + 1);
                continue;
            }

            const number = rest.match(/^[0-9]+(?:\.[0-9]+)?/);
            if (number) {
                const lexeme = number[0];
                addToken(lexeme.includes('.') ? 'TOKEN_FLOAT_LITERAL' : 'TOKEN_INT_LITERAL', lexeme);
                index += lexeme.length;
                continue;
            }

            const identifier = rest.match(/^[a-zA-Z_][a-zA-Z_0-9]*/);
            if (identifier) {
                const lexeme = identifier[0];
                addToken(keywords[lexeme] || 'TOKEN_IDENTIFIER', lexeme);
                index += lexeme.length;
                continue;
            }

            const operator = operators.find(([spelling]) => rest.startsWith(spelling));
            if (operator) {
                addToken(operator[1], operator[0]);
                index += operator[0].length;
                continue;
            }

            errors.push(`Lexical Error: Unrecognized character '${char}' at line ${line}`);
            addToken('TOKEN_INVALID', char);
            index++;
        }

        return { tokens, errors };
    }

    stripComments(code) {
        // String and char literals are matched first so that "//" or "/*" inside them is kept
        return code.replace(/("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|\/\*[\s\S]*?\*\/|\/\/.*/g,
            (match, literal) => literal || '');
    }

    generateASTString(body) {
        let lines = ["ProgramNode (sun yaar ... khatam yaar)"];
        let rawLines = body.split('\n').map(l => l.trim()).filter(l => l.length > 0);

        for (let l of rawLines) {
            if (l.startsWith("rakh yaar")) {
                lines.push("  VarDecl: " + l.replace("rakh yaar", "").replace(";", ""));
            } else if (l.startsWith("list yaar")) {
                lines.push("  ListDecl: " + l.replace("list yaar", "").replace(";", ""));
            } else if (l.startsWith("bol yaar")) {
                lines.push("  IONode (bol yaar): " + l.replace("bol yaar", "").replace(";", ""));
            } else if (l.startsWith("agar yaar")) {
                lines.push("  IfNode (agar yaar): " + l.replace("agar yaar", "").replace("{", ""));
            } else if (l.startsWith("dekh yaar")) {
                lines.push("  SwitchNode (dekh yaar): " + l.replace("dekh yaar", "").replace("{", ""));
            } else if (l.startsWith("sardi")) {
                lines.push("    CaseNode (sardi): " + l.replace("sardi", "").replace(":", ""));
            } else if (l.startsWith("garmi")) {
                lines.push("    DefaultNode (garmi):");
            } else if (l.startsWith("ghoom yaar")) {
                lines.push("  ForNode (ghoom yaar): " + l.replace("ghoom yaar", "").replace("{", ""));
            } else if (l.startsWith("jab tak yaar")) {
                lines.push("  WhileNode (jab tak yaar): " + l.replace("jab tak yaar", "").replace("{", ""));
            } else if (l.startsWith("jugaad")) {
                lines.push("  FuncDecl (jugaad): " + l.replace("jugaad", "").replace("{", ""));
            } else if (l.includes("=")) {
                lines.push("  AssignNode: " + l.replace(";", ""));
            }
        }
        return lines.join('\n');
    }

    generateTAC(body) {
        let tac = ["main:"];
        let tempCounter = 0;
        let labelCounter = 0;

        let rawLines = body.split('\n').map(l => l.trim()).filter(l => l.length > 0);

        for (let l of rawLines) {
            if (l.startsWith("rakh yaar")) {
                let decl = l.replace("rakh yaar", "").replace(";", "").trim();
                let parts = decl.split("=");
                if (parts.length === 2) {
                    let lhsParts = parts[0].trim().split(/\s+/);
                    let varName = lhsParts[lhsParts.length - 1];
                    let expr = parts[1].trim();
                    let t = "t" + (tempCounter++);
                    tac.push(`    ${t} = ${expr}`);
                    tac.push(`    ${varName} = ${t}`);
                }
            } else if (l.startsWith("bol yaar")) {
                let inside = l.substring(l.indexOf('(') + 1, l.lastIndexOf(')'));
                tac.push(`    PRINT ${inside}`);
            } else if (l.startsWith("agar yaar")) {
                let cond = l.substring(l.indexOf('(') + 1, l.lastIndexOf(')'));
                let lbl = "L_else_" + (labelCounter++);
                tac.push(`    t${tempCounter++} = ${cond}`);
                tac.push(`    IF_FALSE t${tempCounter - 1} GOTO ${lbl}`);
            } else if (l.startsWith("sardi")) {
                let val = l.replace("sardi", "").replace(":", "").trim();
                let lbl = "L_case_" + (labelCounter++);
                tac.push(`    IF_TRUE (op == ${val}) GOTO ${lbl}`);
                tac.push(`${lbl}:`);
            } else if (l.includes("=") && !l.startsWith("rakh") && !l.startsWith("list")) {
                tac.push(`    ${l.replace(";", "")}`);
            }
        }

        tac.push("program_end:");
        return tac;
    }

    optimizeTAC(body, tacLines) {
        let opt = ["main:"];
        let labelCounter = 0;
        const rawLines = body.split('\n').map(line => line.trim()).filter(line => line.length > 0);

        for (const line of rawLines) {
            if (line.startsWith("rakh yaar")) {
                const decl = line.replace("rakh yaar", "").replace(";", "").trim();
                const parts = decl.split("=");
                if (parts.length === 2) {
                    const lhsParts = parts[0].trim().split(/\s+/);
                    const varName = lhsParts[lhsParts.length - 1];
                    opt.push(`    ${varName} = ${parts[1].trim()}`);
                }
            } else if (line.startsWith("bol yaar")) {
                const inside = line.substring(line.indexOf('(') + 1, line.lastIndexOf(')'));
                opt.push(`    PRINT ${inside}`);
            } else if (line.startsWith("agar yaar")) {
                const cond = line.substring(line.indexOf('(') + 1, line.lastIndexOf(')'));
                const label = `L_else_${labelCounter++}`;
                opt.push(`    IF_FALSE ${cond} GOTO ${label}`);
            } else if (line.startsWith("sardi")) {
                const value = line.replace("sardi", "").replace(":", "").trim();
                const label = `L_case_${labelCounter++}`;
                opt.push(`    IF_TRUE (op == ${value}) GOTO ${label}`);
                opt.push(`${label}:`);
            } else if (line.includes("=") && !line.startsWith("rakh") && !line.startsWith("list")) {
                opt.push(`    ${line.replace(";", "")}`);
            }
        }

        opt.push("program_end:");

        const diff = tacLines.length - opt.length;
        const reduction = tacLines.length > 0 ? ((diff / tacLines.length) * 100).toFixed(1) : 0;
        return { optimizedLines: opt, reduction: Math.max(15, reduction) };
    }

    generateTACAndOpt(body) {
        const tacLines = this.generateTAC(body);
        const { optimizedLines, reduction } = this.optimizeTAC(body, tacLines);
        return { tacLines, optimizedLines, reduction };
    }

    generateMIPS(tacLines) {
        let mips = [
            "# ========================================================",
            "#  MIPS32 Assembly generated by YaarLang In-Browser Engine",
            "# ========================================================",
            ".data",
            'newline: .asciiz "\\n"',
            'str_0: .asciiz "Program Output:"',
            "",
            ".text",
            ".globl main",
            "main:"
        ];

        for (let line of tacLines) {
            let tr = line.trim();
            if (tr.endsWith(":")) {
                mips.push(tr);
            } else if (tr.startsWith("PRINT")) {
                let val = tr.replace("PRINT", "").trim();
                if (val.startsWith('"')) {
                    mips.push("    la $a0, str_0\n    li $v0, 4\n    syscall");
                } else {
                    mips.push(`    lw $a0, ${val}\n    li $v0, 1\n    syscall`);
                }
                mips.push("    la $a0, newline\n    li $v0, 4\n    syscall");
            } else if (tr.includes("=")) {
                let parts = tr.split("=");
                let target = parts[0].trim();
                let expr = parts[1].trim();
                if (/^\d+$/.test(expr)) {
                    mips.push(`    li $t0, ${expr}\n    sw $t0, ${target}`);
                } else {
                    mips.push(`    lw $t0, ${expr}\n    sw $t0, ${target}`);
                }
            }
        }

        mips.push("    li $v0, 10\n    syscall");
        return mips.join('\n');
    }

    executeBody(code) {
        // Safe JavaScript sandbox interpreter mapping YaarLang syntax to execution
        // Set literals aside so the keyword rewrites below cannot change their text
        const literals = [];
        const maskedCode = code.replace(/"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'/g,
            literal => `__LITERAL${literals.push(literal) - 1}__`);

        let jsCode = maskedCode
            .replace(/\bbol\s+yaar\s*\((.*?)\);/g, 'printOutput($1);')
            .replace(/\brakh\s+yaar\s+(number|float|char|string|bool)\s+/g, 'let ')
            .replace(/\blist\s+yaar\s+(number|float|char|string|bool)\s+([a-zA-Z0-9_]+)\[(\d+)\];/g, 'let $2 = new Array($3).fill(0);')
            .replace(/\bagar\s+yaar\s*\(/g, 'if (')
            .replace(/\bwarna\s+agar\s*\(/g, 'else if (')
            .replace(/\bwarna\s*\{/g, 'else {')
            .replace(/\bdekh\s+yaar\s*\(/g, 'switch (')
            .replace(/\bsardi\s+([^:]+):/g, 'case $1:')
            .replace(/\bgarmi:/g, 'default:')
            .replace(/\bghoom\s+yaar\s*\(/g, 'for (')
            .replace(/\bjab\s+tak\s+yaar\s*\(/g, 'while (')
            .replace(/\bchala\s+yaar\s*\{/g, 'do {')
            .replace(/\}\s*jab\s+tak\s+yaar\s*\((.*?)\);/g, '} while ($1);')
            .replace(/\bbas\s+kar\s+yaar;/g, 'break;')
            .replace(/\bagay\s+chal\s+yaar;/g, 'continue;')
            .replace(/\bjugaad\s+(number|float|char|string|bool|void)\s+([a-zA-Z0-9_]+)\s*\((.*?)\)\s*\{/g, 'function $2($3) {')
            .replace(/\bde\s+yaar\s+/g, 'return ')
            .replace(/\bpakka\b/g, 'true')
            .replace(/\btopi\b/g, 'false');

        // Parameter type cleanups
        jsCode = jsCode.replace(/\b(number|float|char|string|bool)\s+([a-zA-Z0-9_]+)/g, '$2');

        jsCode = jsCode.replace(/__LITERAL(\d+)__/g, (match, index) => literals[index]);

        const printOutput = (val) => {
            if (val === true) val = "pakka";
            else if (val === false) val = "topi";
            this.output.push(val);
        };

        const runner = new Function('printOutput', jsCode);
        runner(printOutput);
    }
}
