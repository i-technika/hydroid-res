# /fix-issue, /open-ms, /close-ms, /auto-ms가 같이 쓰는 절차

스킬 본문이 "공용 절차 X"라고 하면 여기의 그 절을 따른다. 헬퍼는 `python .claude/shared/hydroid_gh.py`
(아래에서 `hgh`)이고 결과는 JSON이다.

## 저장소의 구조

- 마일스톤 `R<k>: ...`마다 **메인 이슈**가 하나 있다(제목 `R<k>: ...`, Type `Task`, label `enhancement`,
  parent 없음, 예: #96). 본문은 [설계 및 개발 로드맵](https://claude.ai/artifact/8T6XejqMo8TRPPcT42UZfF)의
  해당 단계를 가리킨다.
- 마일스톤의 코드는 `main`에서 만든 `step<k>/<영문-slug>` 브랜치에 쌓이고(예: `step4/resource-table`),
  그 브랜치 → `main` PR(예: #77, 제목 `<k>단계: ...`)이 메인 이슈를 닫는다.
- 나머지 이슈는 메인 이슈의 **서브이슈**다. 서브이슈 PR은 `fix/<N>-<slug>` → `step<k>/...`이다.
- 프로젝트는 `Hydroid Project`(`i-technika-com`의 사용자 프로젝트 3번). 필드: `Status`(Todo / In Progress / Done), `단계`(R1~),
  `영역`, `플랫폼`, `res 릴리스`. Status는 프로젝트 자동화가 대부분 바꾼다.
  저장소는 조직(`i-technika`)의 것이고 프로젝트는 사용자의 것이라, `gh ... --project`와 `--json projectItems`로는
  이 프로젝트가 보이지 않는다. 넣는 것은 `hgh copy-fields`, 보는 것은 `hgh fields <N>`으로 한다.
- 담당자는 항상 지금 `gh`에 로그인한 계정이다(`@me`. 이름은 `gh api user --jq .login`). `i-technika`는
  조직이라 담당자가 될 수 없다.
- 이슈를 하나씩 시작시키지 않고 마일스톤 하나를 끝까지 이어서 하는 것은 `/auto-ms`다. 그때는 그 스킬의
  "질문 지점을 바꾸는 표"가 다른 스킬의 **질문 지점**보다 앞선다.
- `hgh kind <N>`의 `kind`가 `main` / `sub` / `other`를 알려 준다.

## CI 범위

`.github/workflows/ci.yml`이 이벤트에 따라 범위를 고른다.

| 범위 | 언제 | job |
| --- | --- | --- |
| quick (5) | `main`이 아닌 브랜치로 가는 PR (서브이슈 PR) | `core (ubuntu-24.04)`, `core (ubuntu-24.04, shared)`, `core (ubuntu-24.04, release)`, `core (Clang, ASan and UBSan)`, `clang-format` |
| full (21) | `main`으로 가는 PR, `main` push, `gh workflow run ci.yml -f scope=full` | 아래 전부 |

full의 21개: 기존 11개 — `core (ubuntu-24.04 / macos-15 / windows-2022)`, 같은 세 OS의 `, shared`,
`core (CMake 3.24)`, `core (installed dependencies)`, `core (Clang, ASan and UBSan)`, `clang-format`,
`golden app builds` — 에 더해 `core (ubuntu-24.04, release)`, `core (windows-2022, release)`(최적화가 내는
경고와 NDEBUG), `core (ubuntu-24.04-arm)`(char가 unsigned인 유일한 러너), `core (Clang, TSan)`(데이터 경합),
`core (WebAssembly)`(유일한 32비트 빌드. Emscripten을 버전을 고정해 설치하고 테스트를 Node에서 돌린다),
`locale tables`(`scripts/gen_locale_data.py`로 `src/core/LocaleDataTables.inc`를, `scripts/gen_xid_tables.py`로
`src/core/XidTables.inc`를, `scripts/gen_plural_rules.py`로 `src/core/PluralRulesTables.inc`를,
`scripts/get_framework.py`로 `framework/`를 다시 만들어 비교. android.googlesource.com에서 내려받으므로 네트워크 문제로 실패할 수 있다),
그리고 `.github/workflows/packages.yml`의 4개 — `packages / package (linux-x64 / linux-arm64 / windows-x64)`,
`packages / package (macos-universal, XCFramework)`(릴리스에 올리는 패키지를 만들고, 그것만으로 `tests/consumer`,
`tests/swift`, `tests/xcode`를 빌드해 돌린다).

full의 job을 더하거나 이름을 바꾸면 `main` ruleset의 필수 검사도 맞춰야 한다. 저장소 설정이므로 직접 바꾸지 않고
개발자에게 알린다.

quick 범위는 Linux뿐이라 MSVC와 macOS를 보지 않는다. 그래서 서브이슈 PR도 머지하기 전에 HEAD에서 full을 한 번
돌린다(아래 **빌드와 테스트**). MSVC 최적화 빌드에서만 나는 경고(#258, #267)도 여기서 드러난다.

full 실행 결과를 확인할 때는 job 이름과 수가 위 목록과 맞는지 본다(빠진 job이 있으면 범위가 quick으로
돈 것이다):
```
gh run view <run id> --json jobs --jq '.jobs[] | "\(.name)\t\(.conclusion)"'
```
CI는 오래 걸리므로 아래 명령을 백그라운드로 돌리고 끝날 때 알림을 받는다. `--watch`와 `gh run watch`는 몇 초마다
GitHub에 물어서, 여러 PR을 함께 진행하면 계정 전체가 나누어 쓰는 API 한도(시간당 5,000회)를 다 쓴다. 쓰지 않는다:
```
until [ "$(gh run view <run id> --json status --jq .status)" = completed ]; do sleep 90; done; gh run view <run id> --json conclusion --jq .conclusion
```
실패하면 `gh run view <id> --log-failed`로 원인을 본다.

## 빌드와 테스트

**빌드와 `ctest`는 이 PC에서 하지 않고 GitHub Actions에서 한다**(개발자 결정, 2026-12-22). 저장소가 공개라서
표준 호스트 러너가 무료이고, 이 PC는 다른 작업과 같이 쓴다. 자체 러너(`self-hosted`)는 쓰지 않는다. 다른
사람의 PR이 그 기계에서 코드를 돌릴 수 있게 되기 때문이다.

| 언제 | 무엇을 |
| --- | --- |
| 작업 중 | 커밋을 push하고 `gh workflow run ci.yml -f scope=quick --ref <브랜치>`. PR을 연 뒤에는 push마다 quick이 저절로 돈다. Windows나 macOS에서만 나는 문제를 볼 때는 `scope=full` |
| 서브이슈 PR 머지 전 | 마지막 HEAD에서 `gh workflow run ci.yml -f scope=full --ref <브랜치>`, 21개 통과 |
| 단계 PR | base가 `main`이라 push마다 full이 저절로 돈다 |

- 실행 id는 `gh run list --workflow ci.yml --branch <브랜치> --event workflow_dispatch --limit 1 --json databaseId,headSha,status`로
  찾고, `headSha`가 `git rev-parse HEAD`와 같은지 본다. 새로 push해서 필요 없어진 실행은 `gh run cancel <id>`로 끝낸다.
- 한 번 도는 데 몇 분이 걸리므로, push하기 전에 고친 곳을 다시 읽어 컴파일 오류를 먼저 거르고 수정은 묶어서 올린다.
- 테스트가 실제로 잡는지 보려고 코드를 일부러 깨 보거나 리뷰어가 주장을 확인할 때는, 작업 브랜치에 올리지 않고
  `tmp/<N>-<slug>` 브랜치에 push해 돌린다. 다 보면 만든 쪽이 `git push origin --delete tmp/<N>-<slug>`로 지운다.
- 이 PC에서 하는 것은 clang-format 확인과 에뮬레이터가 필요한 golden 덤프뿐이다. CI에는 golden을 다시 뜨는 job이 없다.

## Git Bash에서 `gh`에 넘기는 인자

Bash 도구는 Git Bash(MSYS)라서, 네이티브 프로그램(`gh`, `git`, `python`)에 넘기는 인자가 `/` 하나로
시작하면 Windows 경로로 바꾼다. `name=value`, `--opt=value` 꼴이면 `=` 뒤의 값이 `/`로 시작할 때도 바꾼다.
스킬 이름(`/fix-issue`, `/open-ms`, `/close-ms`)으로 시작하는 제목이나 답글이 이렇게 망가진다(#273):

| Bash에서 넘긴 인자 | `gh`가 받는 것 |
| --- | --- |
| `--title "/fix-issue에서 ..."` | `C:/Program Files/Git/fix-issue에서 ...` |
| `-f body=/fix-issue ...`, `--title=/open-ms ...` | `body=C:/Program Files/Git/fix-issue ...`, `--title=C:/Program Files/Git/open-ms ...` |
| `--title "R5: /fix-issue ..."`, ``-f 'body=`/fix-issue` ...'`` | 그대로(`/`가 맨 앞이 아님) |
| `//fix-issue` | `/fix-issue`(MSYS가 `/` 하나를 떼어 낸다) |

- 제목·코멘트·답글(`--title`, `--comment`, `--body`, `-f body=...`)이 `/`로 시작할 수 있으면 Bash에서 명령
  앞에 `MSYS_NO_PATHCONV=1`을 붙이고 글은 작은따옴표로 감싼다(큰따옴표 안의 백틱과 `$`는 명령 치환·변수로
  바뀐다). 이 변수를 붙이면 경로도 바뀌지 않으므로 같은 명령의 `--body-file`, `--input`은 슬래시로 쓴 Windows
  경로(`C:/.../scratchpad/x.md`)로 넘긴다. `/c/...`는 그대로 `gh`에 가서 파일을 못 찾고, 역슬래시 경로는
  따옴표 없이 쓰면 Bash가 역슬래시를 지운다(`C:\Users\x.md` → `C:Usersx.md`).
- PowerShell 도구(5.1)에서 실행해도 `/`는 그대로 가지만, 큰따옴표 안의 백틱은 이스케이프로 사라지고
  (`` "`/fix-issue`에서" `` → `/fix-issue에서`), 인자 안의 `"`는 작은따옴표로 감싸도 사라지며
  (`'/fix-issue "a" b'` → `/fix-issue a b`), `"` 사이에 공백이 있으면 인자가 둘로 갈라진다
  (`'x "a b" y'` → `x a`와 `b y`. `gh`는 `accepts 1 arg(s), received 2`로 실패한다). PowerShell에서는
  작은따옴표로 쓰고, 글에 `"`가 있으면 위의 Bash 방법이나 파일로 넘긴다.
- 본문은 `--body-file <파일>`(`gh api`는 `--input <json>`이나 `-F body=@<파일>`)로 넘기면 파일 안의 글은
  바뀌지 않는다. 이때 경로(`/c/...`)는 MSYS가 Windows 경로로 바르게 바꿔 준다.
- PR이나 이슈를 만들거나 제목을 고친 뒤 `gh pr view <M> --json title` / `gh issue view <N> --json title`로
  제목에 `C:/`가 없는지 본다. `gh pr merge --merge`는 PR 제목을 머지 커밋에 쓰므로, 머지 전에 고쳐야 한다.
  고치는 `gh pr edit <M> --title`, `gh issue edit <N> --title`도 같은 방법으로 넘긴다.

## 서브이슈 등록

작업이나 리뷰에서 나온 문제를 메인 이슈 `<P>`의 서브이슈로 등록한다. 개발자에게 묻지 않고 등록한다.

1. **중복 확인**: 핵심 단어로 `gh issue list --state all --search "<단어>" --json number,title,state`를 찾는다.
   같은 문제를 다루는 열린 이슈가 있으면 등록하지 않고 그 이슈에 근거를 코멘트로 보탠다(새 근거가 있을 때만).
2. **제목**(한국어): 무엇이 어떻게 잘못되는지와 그 결과를 한 줄로. `<무엇이 문제>: <결과나 aapt2와의 차이>`.
   예: `ResScanner가 폴더 이름순으로 파일을 읽음: aapt2의 전체 경로순과 달라 values-land/보다 values/를 먼저 처리`
3. **본문**(한국어, scratchpad 파일에 쓴다):
   - `## 문제`: 근거를 `파일:줄`과 함께. 재현했으면 어떻게, 코드로만 확인했으면 그렇다고 적는다.
   - `## 제안`: 고치는 방법. 여럿이면 `- ` 목록.
   - `## 확인할 것`(있으면): 넣을 테스트, golden.
   - 마지막 줄에 출처: `PR #<M> 리뷰 <번호>번에서 나온 항목입니다.` 또는 `#<N> 작업 중 발견한 항목입니다.`
4. **Type과 label**:

   | 성격 | Type | label |
   | --- | --- | --- |
   | 동작이 틀림, aapt2와 다른 결과, 예외·크래시 | `Bug` | `bug` |
   | 정리, 중복 제거, 성능, 테스트 보강, 빌드·CI | `Task` | `enhancement` |
   | 새 기능, 아직 없는 API | `Feature` | `enhancement` |
   | 문서만 | `Task` | `documentation` |
   | 개발자가 정해야 하는 것 | `Task` | `question` (필요하면 위 label과 함께) |

5. **만들기**: 마일스톤은 메인 이슈의 것, parent는 메인 이슈다.
   ```
   gh issue create --title "<제목>" --body-file <파일> --type <Type> --label <label> \
     --milestone "<메인 이슈의 마일스톤 제목>" --parent <P> --assignee @me \
     [--blocked-by <먼저 끝나야 하는 열린 이슈 번호들>]
   ```
   다른 열린 이슈가 먼저 끝나야 고칠 수 있으면 `--blocked-by`를 붙인다(처리 순서에 쓰인다).
   제목이 `/`로 시작할 수 있으면 공용 절차 **Git Bash에서 `gh`에 넘기는 인자**를 따른다.
6. **프로젝트에 넣기**: `hgh copy-fields <P> <새 번호> --status Todo` (단계·영역·플랫폼·res 릴리스를 메인 이슈와 같게).
7. **확인**: `hgh kind <새 번호>`가 `kind: "sub"`, parent `<P>`, 마일스톤이 맞고, `title`에 `C:/`가 없는지 본다.

등록한 것은 `# / Type / label / 제목 / 출처` 표로 보고한다.

## 처리 순서

`hgh subs <P>`로 열린 서브이슈를 모두 가져와(새로 등록한 것 포함) 처리할 순서를 정한다. 기준은 위에서부터:

1. `blockedBy`, 또는 본문의 "#X 이후", "#X의 결과를 보고" 같은 의존: X 뒤로.
2. `question` label(결정이 필요한 것): 결정을 기다리는 동안 막히는 이슈 앞에 두고 "결정 필요"로 표시.
3. 같은 파일·함수를 고치는 이슈는 이어서 처리한다. 그 안에서는 아래 층(데이터 구조, 파서, 스캐너)을
   먼저 고쳐 위 층의 수정이 그 결과 위에 서게 한다. 충돌과 golden 재생성이 줄어든다.
4. 출력이 바뀌는 `Bug`(golden이 바뀜)를 동작을 그대로 두는 `Task`(정리, 성능)보다 먼저.
5. 나머지는 영향이 큰 것 먼저.

보여 줄 형식(한국어):

| 순서 | # | Type | 제목 | 이유 |
| --- | --- | --- | --- | --- |
| 1 | #80 | Bug | ... | #81·#88과 같은 `ResScanner` 순서를 쓰므로 먼저 |

새로 등록한 이슈는 번호 옆에 `(새)`를 붙인다. 표 아래에 "다음: `/fix-issue <1번 이슈>`"를 적는다.
