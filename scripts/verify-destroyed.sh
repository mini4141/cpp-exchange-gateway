#!/usr/bin/env bash
# Exits non-zero if anything billable from this project is still there. The direct describe calls
# decide; the tagging API is printed as well, but its index can lag by minutes.
set -uo pipefail
cd "$(dirname "$0")/.."
source scripts/lib-aws.sh
aws sts get-caller-identity >/dev/null || exit 2  # an empty answer must mean "gone", not "no access"
FAIL=0
check() {  # check <label> <command...>; the command must succeed and print nothing
  local label="$1" out
  shift
  if ! out="$("$@" 2>&1)"; then
    echo "ERROR $label: $out" | redact; FAIL=1
  elif [ -z "$out" ] || [ "$out" = None ]; then
    echo "ok    $label"
  else
    echo "FAIL  $label: $out" | redact; FAIL=1
  fi
}
TAG='Name=tag:Project,Values=cpp-exchange-gateway'
echo "verify-destroyed $(date -u +%FT%TZ)"
echo "== tagging API (informative)"
aws resourcegroupstaggingapi get-resources --tag-filters Key=Project,Values=cpp-exchange-gateway \
  --query 'ResourceTagMappingList[].ResourceARN' --output text | tr '\t' '\n' | redact
echo "== direct checks"
check "ECS clusters" aws ecs list-clusters --query "clusterArns[?ends_with(@, '/ceg')]" --output text
check "load balancers" aws elbv2 describe-load-balancers --query "LoadBalancers[?LoadBalancerName=='ceg'].LoadBalancerName" --output text
check "target groups" aws elbv2 describe-target-groups --query "TargetGroups[?starts_with(TargetGroupName, 'ceg-')].TargetGroupName" --output text
check "RDS instances" aws rds describe-db-instances --query "DBInstances[?DBInstanceIdentifier=='ceg'].DBInstanceIdentifier" --output text
check "RDS snapshots" aws rds describe-db-snapshots --query "DBSnapshots[?DBInstanceIdentifier=='ceg'].DBSnapshotIdentifier" --output text
check "RDS automated backups" aws rds describe-db-instance-automated-backups --query "DBInstanceAutomatedBackups[?DBInstanceIdentifier=='ceg'].DBInstanceIdentifier" --output text
check "ECR repositories" aws ecr describe-repositories --query "repositories[?starts_with(repositoryName, 'ceg/')].repositoryName" --output text
check "secrets" aws secretsmanager list-secrets --include-planned-deletion --query "SecretList[?starts_with(Name, 'ceg-')].Name" --output text
check "log groups" aws logs describe-log-groups --log-group-name-prefix /ecs/ceg/ --query 'logGroups[].logGroupName' --output text
check "Cloud Map namespaces" aws servicediscovery list-namespaces --query "Namespaces[?Name=='ceg.internal'].Name" --output text
check "NAT gateways" aws ec2 describe-nat-gateways --filter "$TAG" 'Name=state,Values=pending,available' --query 'NatGateways[].NatGatewayId' --output text
check "elastic IPs" aws ec2 describe-addresses --filters "$TAG" --query 'Addresses[].AllocationId' --output text
check "VPCs" aws ec2 describe-vpcs --filters "$TAG" --query 'Vpcs[].VpcId' --output text
check "IAM roles" aws iam list-roles --query "Roles[?starts_with(RoleName, 'ceg-')].RoleName" --output text
if [ "$FAIL" = 0 ]; then echo "verify-destroyed: nothing billable left"; else echo "verify-destroyed: resources remain"; fi
exit "$FAIL"
