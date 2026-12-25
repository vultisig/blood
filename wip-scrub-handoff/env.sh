# Set W to this worktree and O to an output folder outside it, then source this file.
: "${W:?set W to the worktree}" "${O:?set O to an output folder}"
export BLOOD_CACHE_DIR=$O/cache BLOOD_DB=$O/store
export B=$O/blood-dev
