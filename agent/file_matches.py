"""Explain each file independently. Only store locations, fixed labels and archive vocabulary."""

import asyncio
import re
from collections import defaultdict
from pathlib import PurePosixPath

import archive
from mcp.server.fastmcp.exceptions import ToolError

# File scope, archive question, technology, recognizable operation, review guidance.
_RULES = [
    (
        ".py",
        231767,
        "python",
        r"\byield\b",
        "yield",
        "Check when iteration resumes and which state the generator keeps between values.",
    ),
    (
        ".py",
        419163,
        "python",
        r"""__name__\s*==\s*['"]__main__['"]""",
        "__main__ guard",
        "Check which setup runs on direct execution and which runs when another module imports this file.",
    ),
    (
        ".py",
        522563,
        "python",
        r"\benumerate\s*\(",
        "enumerate()",
        "Compare how the loop gets both an index and a value, including which index it starts from.",
    ),
    (
        ".py",
        82831,
        "python",
        r"\.(?:exists|is_file|isfile)\s*\(",
        "file existence check",
        "Compare testing a path first with handling a failed open if the file changes between the two operations.",
    ),
    (
        ".py",
        273192,
        "python",
        r"(?:\bmakedirs|\.mkdir)\s*\(",
        "directory creation",
        "Check what happens if parent directories are missing or the destination already exists.",
    ),
    (
        ".py",
        89228,
        "python",
        r"\b(?:subprocess\.(?:run|Popen|call|check_output|check_call)|os\.system)\s*\(",
        "process launch",
        "Compare how the program passes arguments, receives output and checks the exit status.",
    ),
    (
        ".py",
        3044580,
        "python",
        r"\b(?:multiprocessing|ThreadPoolExecutor|ProcessPoolExecutor|threading\.Thread)\b",
        "concurrent workers",
        "Use the post to decide whether the workload benefits from threads or separate processes.",
    ),
    (
        ".py",
        18011902,
        "pytest",
        r"@pytest\.fixture\b",
        "pytest fixture",
        "Review whether different test inputs could share one parameterized fixture.",
    ),
    (
        ".py",
        24251219,
        "pandas",
        r"\.read_csv\s*\(",
        "read_csv()",
        "Check whether automatic type inference could produce mixed column types while reading the CSV.",
    ),
    (
        ".py",
        16476924,
        "pandas",
        r"\.(?:iterrows|itertuples)\s*\(",
        "DataFrame row iteration",
        "Compare the row representations and costs of iterrows and itertuples.",
    ),
    (
        ".py",
        48001598,
        "pytorch",
        r"\.zero_grad\s*\(",
        "zero_grad()",
        "Check whether each optimization step clears old gradients or accumulates them across batches.",
    ),
    (
        ".py",
        42703500,
        "pytorch",
        r"\btorch\.save\s*\(",
        "torch.save()",
        "Compare saving weights with serializing the whole model and check how the saved state is restored.",
    ),
    (
        ".py",
        38009682,
        "tensorflow",
        r"(?:tf|tensorflow)\.(?:config\.list_physical_devices|test\.is_gpu_available)",
        "device discovery",
        "Use the discussion to verify which accelerator the runtime can actually use.",
    ),
    (
        ".c .h .cpp .hpp .cc",
        605845,
        "c",
        r"\bmalloc\s*\(",
        "malloc()",
        "Review whether a cast is necessary for the allocation and whether the compiler sees the correct declaration.",
    ),
    (
        ".c .h .cpp .hpp .cc",
        1143262,
        "c++",
        r"\b(?:const\s+int\s*\*|int\s*\*\s*const|int\s+const\s*\*)",
        "const-qualified pointer",
        "The placement of const determines whether the pointer or the pointed-to integer can change.",
    ),
    (
        ".c .h",
        572547,
        "c",
        r"^\s*static\s+(?:inline\s+)?\w+",
        "static declaration",
        "Check whether static controls the lifetime of local state or the visibility of a file-level declaration.",
    ),
    (
        ".c .h .cpp .hpp .cc",
        290996,
        "libcurl",
        r"\bCURLINFO_(?:HTTP_CODE|RESPONSE_CODE)\b",
        "libcurl response code",
        "Check how the HTTP response status is retrieved separately from a transport failure.",
    ),
    (
        ".c .h .cpp .hpp .cc",
        16476196,
        "libcurl",
        r"\bcurl_(?:easy|global)_init\s*\(",
        "libcurl initialization",
        "Use the discussion to check how the target links libcurl when the compiler accepts its declarations.",
    ),
    (
        ".c .h .cpp .hpp .cc",
        200469,
        "multithreading",
        r"\b(?:pthread_create|std::thread)\b",
        "thread creation",
        "Review which memory and resources workers share within the process.",
    ),
    (
        ".go",
        2050391,
        "go",
        r"\w+\s*,\s*ok\s*:?=\s*[\w.]+\[",
        "comma-ok lookup",
        "Check how the lookup distinguishes a missing key from a stored zero value.",
    ),
    (
        ".go",
        1760757,
        "go",
        r"\bstrings\.(?:Builder|Join)\b",
        "string assembly",
        "Compare how different concatenation strategies allocate memory as output grows.",
    ),
    (
        ".js .ts .jsx .tsx",
        37576685,
        "javascript",
        r"\.forEach\s*\(\s*async\b",
        "async forEach callback",
        "Check whether the caller waits for each promise before proceeding.",
    ),
    (
        ".js .ts .jsx .tsx",
        195951,
        "javascript",
        r"\.classList\.(?:add|remove|toggle|replace)\s*\(",
        "classList update",
        "Compare updating individual classes with replacing the full class attribute.",
    ),
    (
        ".tsx .jsx",
        22876978,
        "reactjs",
        r"\.map\s*\([^;]*=>",
        "map callback",
        "If this callback renders a list, compare how JSX handles iteration and stable keys.",
    ),
    (
        ".html",
        2530,
        "html",
        r"\bautocomplete\s*=",
        "autocomplete attribute",
        "Check how browsers interpret autocomplete on the form and its individual controls.",
    ),
    (
        ".html",
        134845,
        "html",
        r"""href\s*=\s*["'](?:#["']|javascript:)""",
        "placeholder link",
        "Review how the link behaves when clicked, opened in a new tab or used without scripting.",
    ),
    (
        ".css",
        2189452,
        "css",
        r"^\s*(?:margin|padding)(?:-\w+)?\s*:",
        "box spacing",
        "Check whether the space belongs inside the element’s border or between neighboring boxes.",
    ),
    (
        ".css",
        2610497,
        "css",
        r"::placeholder\b",
        "placeholder selector",
        "Compare how placeholder styling differs from the color of entered text.",
    ),
    (
        ".css",
        3508605,
        "css",
        r"\btransition\s*:\s*height\b",
        "height transition",
        "Check how the transition behaves when one endpoint depends on the content height.",
    ),
    (
        ".sh",
        192249,
        "bash",
        r"\bgetopts?\b",
        "option parsing",
        "Review how command-line flags, values and positional arguments are separated.",
    ),
    (
        ".sh",
        59838,
        "bash",
        r"\[\[?\s*!?\s*-d\s",
        "directory test",
        "Compare the directory test with a generic path existence check.",
    ),
    (
        ".sh",
        8880603,
        "bash",
        r"\bfor\s+\w+\s+in\s+.*\[@\]",
        "array iteration",
        "Check that quoting preserves array entries containing spaces.",
    ),
    (
        "Dockerfile",
        24958140,
        "docker",
        r"^(?:COPY|ADD)\s+",
        "Docker build instruction",
        "Compare COPY and ADD when deciding whether the build needs archive extraction or a plain file transfer.",
    ),
    (
        "compose.yml compose.yaml docker-compose.yml docker-compose.yaml",
        40801772,
        "docker-compose",
        r"^\s*(ports|expose)\s*:",
        "port configuration",
        "Review which ports are published to the host and which services can communicate internally.",
    ),
    (
        "compose.yml compose.yaml docker-compose.yml docker-compose.yaml",
        29377853,
        "docker-compose",
        r"\$\{[A-Za-z_]\w*",
        "variable interpolation",
        "Check whether Compose substitutes a value while reading the file or passes it to the container at runtime.",
    ),
    (
        "package.json",
        18875674,
        "node.js",
        r'"(?:devDependencies|peerDependencies)"\s*:',
        "dependency groups",
        "Review which packages the application needs at runtime and which are needed only for development or supplied by a consumer.",
    ),
    (
        "package.json",
        22343224,
        "node.js",
        r'"\s*:\s*"[\^~]\d',
        "version range",
        "Compare the package updates allowed by caret and tilde version ranges.",
    ),
    (
        ".java",
        1036754,
        "java",
        r"\bThread\.sleep\s*\(",
        "Thread.sleep()",
        "Check whether the waiting thread should release a monitor or simply pause execution.",
    ),
]
RULES = [
    (scope.split(), str(q), tag, re.compile(pattern), label, guide)
    for scope, q, tag, pattern, label, guide in _RULES
]
GUIDE = {q: guide for _, q, _, _, _, guide in RULES}
_catalog = {}


def detections(path, text, positions=None):
    name = PurePosixPath(path)
    rules = [r for r in RULES if name.name in r[0] or name.suffix.lower() in r[0]]
    found = {}
    if not rules:
        return found
    for i, line in enumerate(text.split("\n")):
        if line.lstrip().startswith(("#", "//", "/*", "* ", "<!--")):
            continue
        for _, q, tag, pattern, label, guide in rules:
            if q not in found and pattern.search(line):
                found[q] = (positions[i] if positions else i + 1, tag, label, guide)
    return found


def annotate(rows, signals):
    for row in rows:
        groups = defaultdict(list)
        for ref in row["evidence"]:
            groups[ref["path"]].append(ref)
        row["file_reasons"] = {}
        for path, refs in groups.items():
            qid = str(row["id"])
            op = signals.get(path, {}).get(qid)
            tag = row["topic"]
            terms = []
            for ref in refs:
                for word in ref["kind"].partition(" · ")[2].split(", "):
                    if word in row["matched_terms"] and word not in terms:
                        terms.append(word)
            if op:
                number, _, label, guide = op
                if not any(ref["line"] == number for ref in refs):
                    row["evidence"].append(dict(path=path, line=number, kind=label))
                why = f"Line {number} matches the {label} pattern. {guide}"
                level = "Code pattern"
            elif terms:
                quoted = " and ".join("“" + term + "”" for term in terms)
                places = ", ".join(str(x["line"]) for x in refs if " · " in x["kind"])
                where = "Lines" if ", " in places else "Line"
                why = f"{where} {places} and the question title share {quoted}. "
                why += GUIDE.get(
                    qid,
                    f"Compare how the post uses {quoted} in the context of {tag}. The shared wording alone may be incidental.",
                )
                level = "Shared wording"
            else:
                kind = refs[0]["kind"].lower()
                why = f"The {kind} at line {refs[0]['line']} connects this file to [{tag}]. This is background reading for that tag."
                if kind == "file type":
                    why = f"The {PurePosixPath(path).suffix} extension is associated with [{tag}]. The link points to the first sampled code line. This is language background only."
                level = "Tag only"
            row["file_reasons"][path] = {"reason": why, "level": level, "terms": terms}


async def public_question(qid):
    if qid not in _catalog:
        try:
            info = (await archive.thread(qid)).info
        except ToolError:
            return None
        _catalog[qid] = {k: info[k] for k in ("id", "title", "tags", "url", "votes", "solved")}
    return _catalog[qid]


async def enrich(report, texts):
    """Keep all original matches and independently check each sampled file for direct signals."""
    signals = {path: detections(path, text) for path, text in texts.items()}
    rows = report["recommendations"]
    annotate(rows, signals)
    covered = {(e["path"], r["id"]) for r in rows for e in r["evidence"]}
    extras = []
    wanted = {q for matches in signals.values() for q in matches}
    await asyncio.gather(*(public_question(q) for q in wanted))
    for path, found in signals.items():
        count = 0
        for q, (line, tag, label, _) in found.items():
            if (path, q) in covered or q not in _catalog:
                continue
            extras.append(
                {
                    **_catalog[q],
                    "topic": tag,
                    "matched_terms": [],
                    "match_type": "code_pattern",
                    "evidence": [{"path": path, "line": line, "kind": label}],
                }
            )
            count += 1
            if count == 3:
                break
    annotate(extras, signals)
    for row in extras:
        row["reason"] = next(iter(row["file_reasons"].values()))["reason"]
    report["file_recommendations"] = extras
    report["file_version"] = 1


# Follow-up questions for indirect title matches. Keep them conditional.
GUIDE.update(
    {
        "114543": "Check whether the element being centered is a block or inline content before choosing a centering rule.",
        "1296646": "For tabular data, compare the order of sort keys and how ties are resolved.",
        "13187778": "If this data moves from pandas to NumPy, check which labels and types survive the conversion.",
        "15943769": "If this is a DataFrame, compare counting rows with counting nonempty entries.",
        "1601151": "For SQLite schema setup, check how table existence is determined before running migrations.",
        "1609637": "If several rows are written together, compare batching them in one SQLite statement.",
        "17071871": "For tabular filtering, compare the post’s selection mask with the conditions in this file.",
        "1711631": "For bulk SQLite writes, check where transactions start and end relative to the insert loop.",
        "176918": "If this code looks up list entries, check how duplicate and missing values should be handled.",
        "18664074": "If this connects to PostgreSQL, check which database role and local connection method it uses.",
        "1987694": "For NumPy diagnostics, distinguish truncated display output from missing array values.",
        "215497": "Check which callers should be able to access the Java declaration and whether package boundaries matter.",
        "22907231": "If the file is needed after startup, compare copying it into a running container with including it at build time.",
        "23569441": "If this style targets part of a glyph, review how clipping affects the text layout.",
        "23935141": "If the goal is transferring a built image, compare saving the image with copying files into it.",
        "28663856": "If this operates on NumPy values, compare counting matches across the entire array with counting along one axis.",
        "29480099": "Check which settings belong to the image build and which configure services when they start.",
        "30626030": "If a React view needs updating, check which state or props should trigger the render.",
        "3106452": "For servlet code, check whether request data could be shared across concurrent calls.",
        "31079081": "If this initiates a route change, compare the navigation API with the React Router version in the project.",
        "31466428": "For a service restart, compare the chosen service scope with restarting the full Compose project.",
        "31629389": "For tests using Jest globals, check how the linter identifies the test environment.",
        "33759623": "If this trains a model, check which weights and training state should survive a restart.",
        "34097281": "If tensors leave TensorFlow, review when execution produces a concrete NumPy value.",
        "35594987": "If a Docker build appears stale, check which layers are reused and when a clean build is useful.",
        "363681": "When generating random integers, compare inclusive and exclusive bounds with the required range.",
        "381542": "If this code indexes C arrays, review how array subscripting corresponds to pointer arithmetic.",
        "38987": "When merging dictionaries, decide which input should win if a key appears in both.",
        "39152071": "If this is an Angular form, check where the reactive form directives are imported.",
        "42479902": "For a PyTorch reshape, compare the requested dimensions with the tensor’s underlying storage.",
        "431628": "For database queries, check whether you need a SQL union or a combination of filter predicates.",
        "432112": "For an array lookup, check how to distinguish no match from a first match at index zero.",
        "4455076": "If this selects part of an array, compare row and column indexing on the actual dimensions.",
        "44761748": "For a WebAssembly target, check whether the Python runtime and native dependencies are available.",
        "44785585": "Check whether the task concerns local image cleanup or just rebuilding one image.",
        "46155": "If this accepts email addresses, compare the validation rules with the input formats the application supports.",
        "47068709": "For TensorFlow CPU execution, distinguish an optimization notice from an execution failure.",
        "47981": "For flag manipulation, check whether each operation should set, clear or toggle a bit.",
        "5161951": "If an Android view is involved, check which thread schedules the UI change.",
        "51666736": "For a WebAssembly build, check whether Rust and C dependencies target compatible runtimes.",
        "52683706": "For a browser download, check whether the data is generated on the client or streamed from a server.",
        "52783144": "If this tests a React view, compare a missing element with an element that is present but hidden.",
        "55151041": "If browser APIs are used in Next.js, check whether this code can run during server rendering.",
        "58131892": "For runtime selection, compare the execution constraints of WebAssembly and JVM bytecode.",
        "58173809": "If this changes a Next.js route, check whether the redirect should happen on the server or client.",
        "5947742": "If this prints terminal output, check how color sequences behave when output is redirected.",
        "596351": "For a radio group, check how the selected input is identified among controls with the same name.",
        "65169431": "If this sizes a Next.js image, compare the parent’s dimensions with the image layout settings.",
        "661561": "If this updates a UI from a worker, check how the change is dispatched to the UI thread.",
        "68265863": "For a WebAssembly target, check which Java runtime features the build requires.",
        "6910641": "If this ranks array values, check whether the result needs the values or their original positions.",
        "69692842": "If the build fails, compare the runtime and bundler versions with those in the question.",
        "71706064": "If a React page is rendered on the server, compare its initial HTML with the first client render.",
        "8161836": "For missing values in a data frame, decide which columns should treat missing entries as zero.",
        "8318911": "If this sets a color in HTML, compare legacy attribute parsing with CSS color syntax.",
        "8467424": "If a shell script prints escapes literally, compare how echo and printf interpret the format.",
        "90178": "If this sizes a page section, check whether the parent establishes a height for its children.",
    }
)


def split(row):
    """Expose only the locations and title terms belonging to each file."""
    if not row.get("file_reasons"):
        yield row
        return
    for path, info in row["file_reasons"].items():
        yield {
            **row,
            "file": path,
            "level": info["level"],
            "reason": info["reason"],
            "matched_terms": info["terms"],
            "evidence": [ref for ref in row["evidence"] if ref["path"] == path],
        }
