terraform {
  required_version = ">= 1.9"
  required_providers {
    aws    = { source = "hashicorp/aws", version = "~> 6.0" }
    random = { source = "hashicorp/random", version = "~> 3.6" }
  }
}

provider "aws" {
  region = var.region
  default_tags {
    tags = {
      Project   = "cpp-exchange-gateway"
      Ephemeral = "true"
      ManagedBy = "terraform"
      Owner     = "alvieirvansyah"
    }
  }
}

variable "region" {
  type    = string
  default = "ap-southeast-2"
}

variable "allowed_cidr" {
  description = "Only this address range may reach the console and Grafana: there are no user accounts."
  type        = string
}

variable "desired_count" {
  description = "0 while images are pushed and migrations run, then 1."
  type        = number
  default     = 0
}

locals {
  name      = "ceg"
  namespace = "ceg.internal"
  images    = toset(["gateway", "simulator", "console", "migrate", "prometheus", "grafana"])
}
