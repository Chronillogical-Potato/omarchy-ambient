#!/bin/bash
select="$(dirname "$0")/select"
case ${1:-} in
  "")
    exec "$select" --preview-list all --tuning
    ;;
  background | backgrounds)
    shift
    exec "$select" --preview-list all --tuning "$@"
    ;;
  themes)
    shift
    exec "$select" --list-themes --tsv "$@"
    ;;
  audio | screensaver)
    shift
    exec "$select" --preview-list --tuning "$@"
    ;;
  --*)
    exec "$select" "$@"
    ;;
  *)
    cat=$1
    shift
    exec "$select" --preview-list "$cat" --tuning "$@"
    ;;
esac
