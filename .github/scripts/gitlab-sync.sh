#!/usr/bin/env bash
# GitLab sync, run by .github/workflows/gitlab-sync.yml.
# 1. Copies GitHub dev and main to GitLab.
# 2. Each ready (non-draft) GitLab merge request to dev becomes a GitHub pull request from
#    branch gitlab/<source branch>; later pushes to the MR update it.
# 3. A merged or closed pull request closes its merge request, and a closed merge request
#    closes its pull request.
# Needs GH_TOKEN, GITLAB_TOKEN, GITLAB_PROJECT and GITHUB_REPOSITORY. DRY_RUN=1 only prints
# what it would change.
set -euo pipefail

api="https://gitlab.com/api/v4/projects/${GITLAB_PROJECT//\//%2F}"
gl_git="https://oauth2:${GITLAB_TOKEN}@gitlab.com/${GITLAB_PROJECT}.git"
gh_git="https://x-access-token:${GH_TOKEN}@github.com/${GITHUB_REPOSITORY}.git"

gl() { curl -fsS --max-time 30 --retry 3 -H "Authorization: Bearer ${GITLAB_TOKEN}" "$@"; }
run() {
  if [[ "${DRY_RUN:-}" == 1 ]]; then echo "DRY_RUN: $*" | sed "s/${GITLAB_TOKEN}/***/g; s/${GH_TOKEN}/***/g"; else "$@"; fi
}
note() { run gl -X POST "${api}/merge_requests/$1/notes" --data-urlencode "body=$2" -o /dev/null; }
close_mr() { note "$1" "$2"; run gl -X PUT "${api}/merge_requests/$1" -d state_event=close -o /dev/null; }

work=$(mktemp -d)
git init -q "${work}"
cd "${work}"

for branch in dev main; do
  git fetch -q "${gh_git}" "${branch}"
  run git push -q "${gl_git}" "FETCH_HEAD:refs/heads/${branch}"
done

project_id=$(gl "${api}" | jq -r .id)

gl "${api}/merge_requests?state=opened&target_branch=dev&wip=no&per_page=100" |
  jq -c --argjson pid "${project_id}" '.[] | select(.source_project_id == $pid)' |
  while read -r mr; do
    iid=$(jq -r .iid <<<"${mr}")
    src=$(jq -r .source_branch <<<"${mr}")
    head="gitlab/${src}"
    marker="<!-- gitlab-mr:${iid} -->"
    pr=$(gh pr list -R "${GITHUB_REPOSITORY}" --head "${head}" --state all --json number,state,url,body |
      jq -c --arg m "${marker}" '[.[] | select(.body | contains($m))] | first // empty')
    state=""
    [[ -z "${pr}" ]] || state=$(jq -r .state <<<"${pr}")

    case "${state}" in
      MERGED) close_mr "${iid}" "Merged on GitHub: $(jq -r .url <<<"${pr}")"; continue ;;
      CLOSED) close_mr "${iid}" "The GitHub pull request was closed without merging: $(jq -r .url <<<"${pr}")"; continue ;;
    esac

    git fetch -q "${gl_git}" "refs/heads/${src}" || { echo "::warning::MR !${iid}: cannot fetch ${src}"; continue; }
    run git push -q -f "${gh_git}" "FETCH_HEAD:refs/heads/${head}" ||
      { echo "::warning::MR !${iid}: push to ${head} refused (changes to .github/workflows are not allowed)"; continue; }

    if [[ -z "${state}" ]]; then
      # The @ is broken so GitLab usernames do not ping GitHub accounts of the same name.
      title=$(jq -r .title <<<"${mr}" | sed 's/@/@\xe2\x80\x8b/g')
      body="$(jq -r '.description // ""' <<<"${mr}" | sed 's/@/@\xe2\x80\x8b/g')

---
From GitLab merge request !${iid} by $(jq -r .author.username <<<"${mr}"): $(jq -r .web_url <<<"${mr}")
${marker}"
      url=$(run gh pr create -R "${GITHUB_REPOSITORY}" --base dev --head "${head}" --title "${title}" --body "${body}")
      note "${iid}" "GitHub pull request: ${url}"
    fi
  done

gh pr list -R "${GITHUB_REPOSITORY}" --state open --json number,headRefName,body --limit 200 |
  jq -c '.[] | select(.headRefName | startswith("gitlab/"))' |
  while read -r pr; do
    iid=$(jq -r '.body | capture("<!-- gitlab-mr:(?<i>[0-9]+) -->").i // empty' <<<"${pr}")
    [[ -n "${iid}" ]] || continue
    mr_state=$(gl "${api}/merge_requests/${iid}" | jq -r .state)
    if [[ "${mr_state}" != opened ]]; then
      run gh pr close -R "${GITHUB_REPOSITORY}" "$(jq -r .number <<<"${pr}")" --delete-branch \
        --comment "The GitLab merge request !${iid} was ${mr_state}."
    fi
  done
