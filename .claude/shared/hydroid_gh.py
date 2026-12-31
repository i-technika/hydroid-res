#!/usr/bin/env python3
"""GitHub helpers that /fix-issue, /open-ms, /close-ms and /auto-ms share.

  kind <N>                       what issue N is: a milestone's main issue, a sub-issue of one, or other
  subs <N>                       the sub-issues of main issue N: state, type, labels, what blocks them
  copy-fields <from> <to> [--status S]
                                 put issue or PR <to> in the project with the single-select fields of
                                 <from> (단계, 영역, 플랫폼, res 릴리스), Status left alone unless --status
  fields <N>                     the project fields of issue or PR <N>, Status too; null if it is not in it
  links <PR>                     the issues PR <PR> is linked to (its Development)

Each prints JSON. The repository is the one gh sees from the working directory.
"""

import json
import re
import subprocess
import sys

# The project belongs to a user and the repository to an organization, so an issue's own projectItems
# leaves it out, and `gh ... --project` does not find it: go to the project, and look in its items.
PROJECT_OWNER = "i-technika-com"
PROJECT_NUMBER = 3
PROJECT_TITLE = "Hydroid Project"
MILESTONE_TITLE = re.compile(r"R(\d+):")


def gh(*args):
    out = subprocess.run(["gh", *args], capture_output=True, text=True, encoding="utf-8")
    if out.returncode != 0:
        sys.exit(f"gh {' '.join(args[:2])} failed:\n{out.stderr}")
    return out.stdout


def graphql(query, **variables):
    args = ["api", "graphql", "-f", f"query={query}"]
    for name, value in variables.items():
        args += ["-F" if isinstance(value, int) else "-f", f"{name}={value}"]
    data = json.loads(gh(*args))
    if data.get("errors"):
        sys.exit(json.dumps(data["errors"], ensure_ascii=False, indent=2))
    return data["data"]


def repo():
    owner, name = gh("repo", "view", "--json", "nameWithOwner", "-q", ".nameWithOwner").strip().split("/")
    return owner, name


def emit(value):
    sys.stdout.reconfigure(encoding="utf-8")
    print(json.dumps(value, ensure_ascii=False, indent=2))


def is_main(issue):
    """A milestone's main issue: no parent, a milestone "R<k>: ...", and a title that starts "R<k>:"."""
    milestone = (issue.get("milestone") or {}).get("title", "")
    m = MILESTONE_TITLE.match(milestone)
    return not issue.get("parent") and m is not None and issue["title"].startswith(f"R{m.group(1)}:")


def kind(number):
    owner, name = repo()
    issue = graphql(
        """query($o:String!,$r:String!,$n:Int!){repository(owner:$o,name:$r){issue(number:$n){
             number title state url issueType{name} milestone{number title}
             labels(first:20){nodes{name}} assignees(first:10){nodes{login}}
             parent{number title state milestone{number title} parent{number}}
             subIssues(first:1){totalCount}}}}""",
        o=owner, r=name, n=number,
    )["repository"]["issue"]
    if issue is None:
        sys.exit(f"#{number} is not an issue")
    parent = issue["parent"]
    if is_main(issue):
        what = "main"
    elif parent and not parent.get("parent") and is_main({**parent, "parent": None}):
        what = "sub"
    else:
        what = "other"
    milestone = (issue["milestone"] or (parent or {}).get("milestone") or {})
    m = MILESTONE_TITLE.match(milestone.get("title", ""))
    emit({
        "number": issue["number"],
        "kind": what,
        "title": issue["title"],
        "state": issue["state"],
        "url": issue["url"],
        "type": (issue["issueType"] or {}).get("name"),
        "labels": [l["name"] for l in issue["labels"]["nodes"]],
        "assignees": [a["login"] for a in issue["assignees"]["nodes"]],
        "milestone": issue["milestone"],
        "step": int(m.group(1)) if m else None,
        "parent": {"number": parent["number"], "title": parent["title"], "state": parent["state"]}
        if parent else None,
        "subIssues": issue["subIssues"]["totalCount"],
    })


def subs(number):
    owner, name = repo()
    issue = graphql(
        """query($o:String!,$r:String!,$n:Int!){repository(owner:$o,name:$r){issue(number:$n){
             number title subIssues(first:100){nodes{
               number title state url issueType{name} labels(first:20){nodes{name}}
               assignees(first:10){nodes{login}}
               blockedBy(first:20){nodes{number state}} blocking(first:20){nodes{number state}}}}}}}""",
        o=owner, r=name, n=number,
    )["repository"]["issue"]
    emit([
        {
            "number": s["number"],
            "state": s["state"],
            "type": (s["issueType"] or {}).get("name"),
            "labels": [l["name"] for l in s["labels"]["nodes"]],
            "assignees": [a["login"] for a in s["assignees"]["nodes"]],
            "blockedBy": [b["number"] for b in s["blockedBy"]["nodes"] if b["state"] == "OPEN"],
            "blocking": [b["number"] for b in s["blocking"]["nodes"] if b["state"] == "OPEN"],
            "title": s["title"],
        }
        for s in issue["subIssues"]["nodes"]
    ])


ITEMS = """query($u:String!,$p:Int!,$after:String){user(login:$u){projectV2(number:$p){id
             items(first:100,after:$after){pageInfo{hasNextPage endCursor} nodes{id
               content{... on Issue{number repository{nameWithOwner}}
                       ... on PullRequest{number repository{nameWithOwner}}}
               fieldValues(first:30){nodes{... on ProjectV2ItemFieldSingleSelectValue{
                 optionId name field{... on ProjectV2SingleSelectField{id name}}}}}}}}}}"""


def content_id(owner, name, number):
    node = graphql(
        """query($o:String!,$r:String!,$n:Int!){repository(owner:$o,name:$r){issueOrPullRequest(number:$n){
             ... on Issue{id} ... on PullRequest{id}}}}""",
        o=owner, r=name, n=number,
    )["repository"]["issueOrPullRequest"]
    if node is None:
        sys.exit(f"#{number} is neither an issue nor a pull request")
    return node["id"]


def project_items(owner, name, *numbers):
    """The project's id, and the item of each number that has one."""
    found = {}
    page = {}
    while True:
        user = graphql(ITEMS, u=PROJECT_OWNER, p=PROJECT_NUMBER, **page)["user"]
        project = (user or {}).get("projectV2")
        if project is None:
            sys.exit(f"cannot see project {PROJECT_NUMBER} of {PROJECT_OWNER}")
        for item in project["items"]["nodes"]:
            of = item["content"] or {}
            if of.get("number") in numbers and of["repository"]["nameWithOwner"] == f"{owner}/{name}":
                found[of["number"]] = item
        info = project["items"]["pageInfo"]
        if len(found) == len(set(numbers)) or not info["hasNextPage"]:
            return project["id"], found
        page = {"after": info["endCursor"]}


def select_values(item):
    return [v for v in item["fieldValues"]["nodes"] if v.get("field")]


def fields(number):
    owner, name = repo()
    _, items = project_items(owner, name, number)
    item = items.get(number)
    emit({
        "number": number,
        "project": PROJECT_TITLE if item else None,
        "fields": {v["field"]["name"]: v["name"] for v in select_values(item)} if item else None,
    })


def set_option(project, item, field, option):
    graphql(
        """mutation($p:ID!,$i:ID!,$f:ID!,$o:String!){updateProjectV2ItemFieldValue(input:{
             projectId:$p,itemId:$i,fieldId:$f,value:{singleSelectOptionId:$o}}){projectV2Item{id}}}""",
        p=project, i=item, f=field, o=option,
    )


def copy_fields(source, target, status=None):
    owner, name = repo()
    project, items = project_items(owner, name, source, target)
    src = items.get(source)
    if src is None:
        sys.exit(f"#{source} is not in {PROJECT_TITLE}")
    dst = items.get(target)
    if dst is None:
        added = graphql(
            """mutation($p:ID!,$c:ID!){addProjectV2ItemById(input:{projectId:$p,contentId:$c}){item{id}}}""",
            p=project, c=content_id(owner, name, target),
        )
        dst = added["addProjectV2ItemById"]["item"]
    copied = {}
    for value in select_values(src):
        field = value["field"]
        if field["name"] == "Status":
            continue
        set_option(project, dst["id"], field["id"], value["optionId"])
        copied[field["name"]] = value["name"]
    if status:
        choices = graphql(
            """query($p:ID!){node(id:$p){... on ProjectV2{field(name:"Status"){
                 ... on ProjectV2SingleSelectField{id options{id name}}}}}}""",
            p=project,
        )["node"]["field"]
        option = next((o["id"] for o in choices["options"] if o["name"] == status), None)
        if option is None:
            sys.exit(f"Status has no option {status!r}: {[o['name'] for o in choices['options']]}")
        set_option(project, dst["id"], choices["id"], option)
        copied["Status"] = status
    emit({"target": target, "project": PROJECT_TITLE, "fields": copied})


def links(number):
    owner, name = repo()
    pr = graphql(
        """query($o:String!,$r:String!,$n:Int!){repository(owner:$o,name:$r){pullRequest(number:$n){
             number baseRefName headRefName closingIssuesReferences(first:20){nodes{number}}}}}""",
        o=owner, r=name, n=number,
    )["repository"]["pullRequest"]
    emit({
        "pr": pr["number"],
        "base": pr["baseRefName"],
        "head": pr["headRefName"],
        "linkedIssues": [i["number"] for i in pr["closingIssuesReferences"]["nodes"]],
    })


def main(argv):
    if len(argv) >= 2 and argv[0] in ("kind", "subs", "fields", "links"):
        {"kind": kind, "subs": subs, "fields": fields, "links": links}[argv[0]](int(argv[1].lstrip("#")))
    elif len(argv) >= 3 and argv[0] == "copy-fields":
        status = None
        if "--status" in argv:
            status = argv[argv.index("--status") + 1]
        copy_fields(int(argv[1].lstrip("#")), int(argv[2].lstrip("#")), status)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
