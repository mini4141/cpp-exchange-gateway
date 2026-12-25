#!/usr/bin/env bash
# Shared by the cloud scripts. Always the "deployer" profile and one region.
source scripts/lib.sh
export AWS_PROFILE=deployer AWS_REGION=ap-southeast-2 AWS_PAGER=""
TF="terraform -chdir=infra"
IMAGES="gateway simulator console migrate prometheus grafana"

# The Windows build of the AWS CLI ends lines with CR LF, which would end up inside captured ids.
aws() { command aws "$@" | tr -d '\r'; }
