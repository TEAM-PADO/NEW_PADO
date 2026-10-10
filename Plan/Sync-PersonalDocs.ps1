[CmdletBinding()]
param([string]$PlanRoot = '', [switch]$Check)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object System.Text.UTF8Encoding($false, $true)
$config = @'
{
  "source": "\uae30\ud68d_PM/00_\uac8c\uc784\uae30\ud68d.md",
  "contextSection": "\uccab \uac1c\ubc1c \ubc94\uc704\uc640 \ub2f4\ub2f9",
  "kickoffHeader": "| \ub2f4\ub2f9 | \uccab \uc0b0\ucd9c\ubb3c\uacfc \uc6b0\uc120 \uc5f0\uacb0 | \ud655\uc778\ud560 \uc644\ub8cc \uadfc\uac70 | \ud604\uc7ac \uc0c1\ud0dc |",
  "connectionHeader": "| \uc5f0\uacb0 | \ud569\uc758\ud560 \ub0b4\uc6a9 | \ud604\uc7ac \uc0c1\ud0dc |",
  "criteriaHeader": "| \ud655\uc778\ud560 \ub0b4\uc6a9 | \uc644\ub8cc \uae30\uc900\uc548 \ub610\ub294 \ud3c9\uac00\ud560 \uc9c8\ubb38 | \uad00\ub828 \ud1b5\ud569 \ud655\uc778 | \uc0c1\ud0dc |",
  "integrationSection": "\ud1b5\ud569 \ud655\uc778 \uae30\ub85d",
  "integrationHeader": "| ID | \ud655\uc778\ud560 \uc0c1\ud669 | \uae30\ub300 \uacb0\uacfc | \uad00\ub828 \uc5ed\ud560 | \uacb0\uacfc |",
  "format": {
    "kickoffTitle": "\uac1c\ubc1c \ucc29\uc218 \uc790\ub8cc",
    "scopeNote": "\ud604\uc7ac \ub2e8\uacc4\ub294 \ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785\uc785\ub2c8\ub2e4. \uc544\ub798 \ub2f4\ub2f9 \uc791\uc5c5\uc5d0\ub294 \uc804\uccb4 \uac8c\uc784\uc758 \ud6c4\uc18d \ubc29\ud5a5\ub3c4 \ud3ec\ud568\ub418\ubbc0\ub85c, \uc774\ubc88\uc5d0\ub294 \uccab \uc0b0\ucd9c\ubb3c\uacfc \ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \ud655\uc778 \uc870\uac74\uc744 \uae30\uc900\uc73c\ub85c \ucc29\uc218\ud569\ub2c8\ub2e4. \ub2e8\uacc4\ubcc4 \ubc94\uc704\ub294 \ub2e4\uc74c \uae30\ubcf8\uae30\ud68d\uc11c \ubcf8\ubb38\uc744 \uc801\uc6a9\ud569\ub2c8\ub2e4.",
    "firstTitle": "\uba3c\uc800 \ub9cc\ub4e4 \uc0b0\ucd9c\ubb3c",
    "referencesTitle": "\uad6c\ud604\ud560 \ub54c \ud568\uaed8 \ubcfc \uae30\ubcf8\uae30\ud68d\uc11c \uc808",
    "referenceHeader": "| \uae30\ubcf8\uae30\ud68d\uc11c\uc758 \uc808 | \ud655\uc778\ud560 \uad6c\ud604 \ub0b4\uc6a9 |",
    "connectionsTitle": "\ub2e4\ub978 \ub2f4\ub2f9\uacfc \uba3c\uc800 \ud569\uc758\ud560 \ub370\uc774\ud130",
    "criteriaTitle": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \uad6c\ud604 \ud655\uc778 \uc870\uac74",
    "criteriaNote": "\ub2f4\ub2f9 \uae30\ub2a5\uacfc \ub2e4\ub978 \uae30\ub2a5\uc758 \uc5f0\uacb0 \uacb0\uacfc\ub97c \ud655\uc778\ud560 \uae30\uc874 \uc870\uac74\uc785\ub2c8\ub2e4. \ub2e4\ub978 \ub2f4\ub2f9\uc758 \uae30\ub2a5\uc740 \uc5ed\ud560 \uacbd\uacc4\uc5d0 \ub530\ub77c \uc5f0\uacb0\ud569\ub2c8\ub2e4. \uc2b9\uc778\ub41c \uc218\uce58\ub294 \uc2dc\ud5d8\uac12\uc774\uba70 \ucd5c\uc885 \uc218\uce58\uc640 \uad6c\ubd84\ud569\ub2c8\ub2e4. \uae30\ub300 \uacb0\uacfc\uc5d0 \ubbf8\uc815 \ud56d\ubaa9\uc774 \uc788\uc73c\uba74 \uacb0\uc815\uacfc \uac80\uc99d\uc774 \ub05d\ub098\uae30 \uc804\uae4c\uc9c0 \uc644\ub8cc\ub85c \ud310\uc815\ud558\uc9c0 \uc54a\uc2b5\ub2c8\ub2e4.",
    "inputTitle": "\ud0c4\uc885 \uc120\ud0dd\uacfc \ubb3c\ud488 \uc774\ub3d9\uc758 \uc0c1\uc138 \ud655\uc778",
    "unresolvedNote": "\uad6c\uccb4\uc801\uc778 \ud568\uc218\u00b7\uc774\ubca4\ud2b8 \uc774\ub984\uacfc \uc790\ub8cc \uad6c\uc870, \uc800\uc7a5\u00b7\ud1b5\uc2e0 \ubc29\uc2dd\uc740 \uc704 \uc5f0\uacb0 \uc790\ub8cc\uc5d0\uc11c \ud569\uc758\ud560 \uad6c\ud604 \ud56d\ubaa9\uc785\ub2c8\ub2e4. \ub2f4\ub2f9\uc790\uac00 \uc2dc\ud5d8 \uc870\uc808\uc744 \ub9e1\uc740 \uc218\uce58\uc640 \uacf5\uac04\u00b7\ud654\uba74 \ucd08\uc548\uc740 \uc2e4\uc81c \uad6c\ud604 \ud6c4 \uac80\ud1a0\ud558\uba70, \uc774 \ubb38\uc11c \uc791\uc131\ub9cc\uc73c\ub85c \uad6c\ud604 \ub610\ub294 \uac80\uc99d \uc644\ub8cc\ub97c \ub73b\ud558\uc9c0 \uc54a\uc2b5\ub2c8\ub2e4."
  },
  "roles": [
    {
      "name": "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4",
      "path": "\ub124\ud2b8\uc6cc\ud06c_\ucf54\uc5b4/03_\ub124\ud2b8\uc6cc\ud06c_\ucf54\uc5b4.md",
      "section": "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4 \ub2f4\ub2f9 \uc791\uc5c5",
      "connections": [
        "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4 \ub2f4\ub2f9\uacfc \ud50c\ub808\uc774\uc5b4 \uc804\ud22c \ub2f4\ub2f9",
        "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4 \ub2f4\ub2f9\uacfc \uc804 \ub2f4\ub2f9",
        "UI\uc640 \uae30\ub2a5 \ub2f4\ub2f9"
      ],
      "checks": [
        "\ucd9c\uaca9",
        "\uc804\uc6d0 \uc900\ube44\uc640 \ud569\ub958 \ub9c8\uac10 \ubc0f \ucf54\uc5b4 \uc7a0\uae08 \ud574\uc81c",
        "\uacf5\uc6a9 \ubcf4\uae09 \uad8c\ucd1d",
        "\ud611\ub3d9 \uc0c1\ud0dc",
        "\ud0c8\ucd9c \ub300\uae30",
        "\ubc14\ub2e5\uacfc \uc2dc\uccb4 \ubb3c\ud488 \ubcf4\uc874",
        "\uc18c\uc720\uad8c\uacfc \uc800\uc7a5",
        "\uac1c\uc778 \ud0c8\ucd9c\uacfc \uc5f0\uacb0 \uc885\ub8cc",
        "\uac1c\uc778 \uac70\uc810\uacfc \ub2e4\uc74c \ucd9c\uaca9",
        "\uccab \ud68c\uc218 \ud018\uc2a4\ud2b8",
        "\uc815\uac70\uc7a5 \uc900\ube44\uc640 \uc2e0\uaddc \ud569\ub958",
        "\uac1c\uc778 \ubcf4\uae09\uc758 \uc6a9\ub7c9 \ubd80\uc871",
        "\ud035\uc2ac\ub86f \ub4f1\ub85d\uacfc \ubc88\ud638 \ud0a4 \uc0ac\uc6a9",
        "\uad8c\ucd1d \uc7a5\ucc29\uacfc \ubcf4\uad00 \ubc0f \ud574\uc81c"
      ],
      "integration": [
        "V17",
        "V20",
        "V21",
        "V22",
        "V23"
      ],
      "references": [
        {
          "heading": "\uba40\ud2f0\uc640 \uc815\uac70\uc7a5",
          "purpose": "\ud30c\ud2f0 \uc720\uc9c0, \uc774\ud0c8\u00b7\ud574\uc0b0, \ud638\uc2a4\ud2b8\uc640 \ucc38\uac00\uc790\uc758 \uc5f0\uacb0 \uc885\ub8cc"
        },
        {
          "heading": "\ucf54\uc5b4\uc640 \ucd9c\uaca9",
          "purpose": "\uc900\ube44\u00b7\ud569\ub958 \ub9c8\uac10\u00b7\ub85c\ub529\u00b7\uc2dc\uc791, \ucf54\uc5b4 \uac80\uc0ac\u00b7\uc7a0\uae08\u00b7\uc18c\ube44\u00b7\uc7a0\uae08 \ud574\uc81c"
        },
        {
          "heading": "\ud0c8\ucd9c\uacfc \uc800\uc7a5",
          "purpose": "\uac1c\uc778 \ud0c8\ucd9c, \uacb0\uacfc \ud310\uc815\uacfc \ubb3c\ud488 \uc800\uc7a5"
        },
        {
          "heading": "\uac1c\uc778 \ucc3d\uace0\uc758 \uac80\uc99d \ubc94\uc704",
          "purpose": "\ucc3d\uace0 \uc785\ucd9c\uace0\uc640 \uc7a0\uae34 \ucf54\uc5b4, \uac1c\uc778 \uc800\uc7a5"
        },
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785\uc758 \uccab \ud68c\uc218 \ud018\uc2a4\ud2b8",
          "purpose": "\uc218\ub77d\u00b7\uc81c\ucd9c\u00b7\ucc28\uac10\u00b7\ubcf4\uc0c1\uacfc \uac1c\uc778\ubcc4 \ud55c \ubc88 \uc644\ub8cc"
        },
        {
          "heading": "\uc5ed\ud560 \uacbd\uacc4\uc640 \uc5f0\uacb0",
          "purpose": "\uac8c\uc784 \uacb0\uacfc \ud310\uc815\uacfc \uac1c\uc778 \uc0c1\ud0dc \ubcc0\uacbd API\uc758 \ub2f4\ub2f9 \uacbd\uacc4"
        }
      ]
    },
    {
      "name": "\ub808\ubca8\ub514\uc790\uc774\ub108",
      "path": "\ub808\ubca8\ub514\uc790\uc774\ub108/02_\ub808\ubca8\ub514\uc790\uc774\ub108.md",
      "section": "\ub808\ubca8\ub514\uc790\uc774\ub108 \ub2f4\ub2f9 \uc791\uc5c5",
      "connections": [
        "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4 \ub2f4\ub2f9\uacfc \uc804 \ub2f4\ub2f9",
        "\ub808\ubca8\uacfc AI \ubc0f \ud50c\ub808\uc774\uc5b4 \uc804\ud22c",
        "UI\uc640 \uae30\ub2a5 \ub2f4\ub2f9"
      ],
      "checks": [
        "\uae30\ubcf8 \ud50c\ub808\uc774\uc640 \uadc0\ud658",
        "\uccab \ub9f5\uacfc \ubc18\ubcf5 \uc870\uac74",
        "\uacf5\uc6a9 \ubcf4\uae09 \uad8c\ucd1d",
        "\uccab \uc0ac\uaca9 \uc8fc\ubbfc\uc758 \ub300\uc751 \uae30\ud68c",
        "\ud0c8\ucd9c \ub300\uae30",
        "NPC \uc0c1\ud638\uc791\uc6a9 \uac70\ub9ac",
        "\uc591\ucabd \uc5c4\ud3d0\uc640 \uc881\uc740 \uc2e4\ub0b4",
        "\ucd1d\uad6c \uc55e \ubcbd\uc758 \uc0ac\uaca9 \ucc28\ub2e8",
        "\ud30c\ubc0d \uc9c1\uc811 \ubc30\uce58\ub7c9\uacfc \ucc3d\uace0",
        "\ubc14\ub2e5 \uc90d\uae30\uc640 \uc2dc\uccb4 \uc870\uc0ac \uac70\ub9ac \ubc0f \uac00\ub9bc"
      ],
      "integration": [],
      "references": [
        {
          "heading": "\uc9c0\ud558 \ub3c4\uc2dc\uc640 \uc815\uac70\uc7a5",
          "purpose": "\uac1c\uc778 \ubc29\u00b7\ucea0\ud504\u00b7\uc815\uac70\uc7a5\uacfc \uc0c1\ub300 \ucc28\uc6d0 \ud3d0\ud5c8 \ub3c4\uc2dc\uc758 \uacf5\uac04 \uad6c\ubd84"
        },
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785\uc758 \uccab \ub9f5 \uc81c\uc791 \ubc94\uc704",
          "purpose": "\ud55c \uce35, \uc2e4\uc678\uc640 \uc881\uc740 \uc2e4\ub0b4, \ub450 \uacbd\ub85c\uc640 \ucd9c\uaca9\u00b7\ud0c8\ucd9c"
        },
        {
          "heading": "\uccab \ub9f5\uc758 \ubc30\uce58 \ubc29\ud5a5\uacfc \uc2dc\ud5d8 \uce58\uc218",
          "purpose": "\uc8fc\ubbfc\uacfc \ubb3c\ud488\uc758 \uad6c\uc5ed\ubcc4 \ubc30\ubd84, \uc870\uc808 \uac00\ub2a5\ud55c \uacf5\uac04 \uce58\uc218"
        },
        {
          "heading": "\ub9f5\uc5d0 \uc9c1\uc811 \ubc30\uce58\ud558\ub294 \ud30c\ubc0d \uc2dc\ud5d8\ub7c9",
          "purpose": "\ubb3c\ud488 \ubb36\uc74c\u00b7\uc218\ub7c9\u00b7\ubb34\uac8c\uc640 \uc9c0\uae09\u00b7\uc804\ub9ac\ud488\uc758 \uad6c\ubd84"
        },
        {
          "heading": "\uc2dc\uac04\uc774 \uac78\ub9ac\ub294 \ud589\ub3d9\uacfc \uc0c1\ud638\uc791\uc6a9",
          "purpose": "\uc0c1\ud638\uc791\uc6a9 \uac70\ub9ac\uc640 \ubcbd \ucc28\ub2e8, \ud589\ub3d9 \uc911\ub2e8\uc5d0 \ud544\uc694\ud55c \uacf5\uac04 \uc870\uac74"
        },
        {
          "heading": "\uc774\ubbf8\uc9c0 \uc790\ub8cc",
          "purpose": "\uccab \ub9f5\uc758 \ubc30\uce58 \ucc38\uace0\uc640 \ubd84\uc704\uae30 \ucc38\uace0 \uad6c\ubd84"
        }
      ]
    },
    {
      "name": "AI \ud504\ub85c\uadf8\ub798\uba38",
      "path": "AI_\ud504\ub85c\uadf8\ub798\uba38/04_AI_\ud504\ub85c\uadf8\ub798\uba38.md",
      "section": "AI \ud504\ub85c\uadf8\ub798\uba38 \ub2f4\ub2f9 \uc791\uc5c5",
      "connections": [
        "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4 \ub2f4\ub2f9\uacfc \uc804 \ub2f4\ub2f9",
        "AI\uc640 \ud50c\ub808\uc774\uc5b4 \uc804\ud22c \ubc0f UI",
        "\ub808\ubca8\uacfc AI \ubc0f \ud50c\ub808\uc774\uc5b4 \uc804\ud22c"
      ],
      "checks": [
        "\uccab \uc0ac\uaca9 \uc8fc\ubbfc\uc758 \ub300\uc751 \uae30\ud68c",
        "\uc8fc\ubbfc \uc18c\ub9ac \uc870\uc0ac\uc640 \uc21c\ucc30 \ubcf5\uadc0",
        "\uae30\ubcf8\ud0c4\uacfc \uace0\uae09\ud0c4 \ucc28\uc774",
        "\uad8c\ucd1d \uc0ac\uaca9\uacfc \uba38\ub9ac \ud53c\ud574",
        "\uc8fc\ubbfc \uc7ac\uc0dd\uc131\uacfc \uc804\ub9ac\ud488"
      ],
      "integration": [],
      "references": [
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \uccab \uc801 \uad6c\uc131",
          "purpose": "\uc8fc\ubbfc 1\uc885, \uace0\uc815 \ucd5c\ucd08 \ubc30\uce58\u00b7\uc7ac\uc0dd\uc131\u00b7\uc804\ub9ac\ud488"
        },
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \uccab \uc8fc\ubbfc\uc758 \ud0d0\uc9c0\uc640 \uc870\uc900 \ud45c\uc2dc",
          "purpose": "\ud0d0\uc9c0\u00b7\uc870\uc0ac\u00b7\ubcf5\uadc0\u00b7\ud45c\uc801\u00b7\uc0ac\uaca9 \uc900\ube44\uc640 \uc804\ud22c \uc2e0\ud638"
        },
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \uc8fc\ubbfc \uc804\ud22c\uc640 \uae30\uc808 \ubc0f \uc18c\uc0dd, \ud0c8\ucd9c\uc758 \uc2b9\uc778\ub41c \uc2dc\ud5d8\uac12",
          "purpose": "\uccb4\ub825\u00b7\ud53c\ud574\u00b7\uc0ac\uaca9 \uc900\ube44\u00b7\ubc1c\uc0ac \uac04\uaca9\uacfc \uae30\uc808 \ub300\uc0c1 \uc0c1\ud0dc"
        },
        {
          "heading": "\uc0ac\ub9dd\uc790 \ubb3c\ud488",
          "purpose": "\uc0ac\ub9dd \uacb0\uacfc\uc640 \uc2dc\uccb4\u00b7\ubb3c\ud488 \ud68c\uc218\uc758 \uc5f0\uacb0"
        },
        {
          "heading": "\uc5ed\ud560 \uacbd\uacc4\uc640 \uc5f0\uacb0",
          "purpose": "\uc801 \ud53c\ud574\u00b7\uc0ac\ub9dd \uc774\ubca4\ud2b8\uc640 \ud50c\ub808\uc774\uc5b4 \ud53c\ud574, \uac8c\uc784 \uacb0\uacfc \ud310\uc815\uc758 \uad6c\ubd84"
        }
      ]
    },
    {
      "name": "\ud50c\ub808\uc774\uc5b4 \uc804\ud22c",
      "path": "\ud50c\ub808\uc774\uc5b4_\uc804\ud22c/05_\ud50c\ub808\uc774\uc5b4_\uc804\ud22c.md",
      "section": "\ud50c\ub808\uc774\uc5b4 \uc804\ud22c \ub2f4\ub2f9 \uc791\uc5c5",
      "connections": [
        "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4 \ub2f4\ub2f9\uacfc \ud50c\ub808\uc774\uc5b4 \uc804\ud22c \ub2f4\ub2f9",
        "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4 \ub2f4\ub2f9\uacfc \uc804 \ub2f4\ub2f9",
        "AI\uc640 \ud50c\ub808\uc774\uc5b4 \uc804\ud22c \ubc0f UI",
        "\ub808\ubca8\uacfc AI \ubc0f \ud50c\ub808\uc774\uc5b4 \uc804\ud22c",
        "UI\uc640 \uae30\ub2a5 \ub2f4\ub2f9"
      ],
      "checks": [
        "\uae30\ubcf8\ud0c4\uacfc \uace0\uae09\ud0c4 \ucc28\uc774",
        "\uc7ac\uc7a5\uc804\uacfc \ud0c4\uc885 \uc804\ud658",
        "\uad8c\ucd1d \uc0ac\uaca9\uacfc \uba38\ub9ac \ud53c\ud574",
        "\ud0c4\uc57d \uc218\uae09",
        "\uacf5\uc6a9 \ubcf4\uae09 \uad8c\ucd1d",
        "\ud611\ub3d9 \uc0c1\ud0dc",
        "\uc8fc\ubbfc \uc7ac\uc0dd\uc131\uacfc \uc804\ub9ac\ud488",
        "\uae30\ubcf8 \uc778\ubca4\ud1a0\ub9ac\uc640 \ud68c\uc218\ud488",
        "\ubc14\ub2e5\uacfc \uc2dc\uccb4 \ubb3c\ud488 \ubcf4\uc874",
        "\ud68c\ubcf5\ud488",
        "\uc18c\uc720\uad8c\uacfc \uc800\uc7a5",
        "\ucd5c\ub300 \uccb4\ub825\uc5d0\uc11c \ud68c\ubcf5\ud488",
        "\uc778\ubca4\ud1a0\ub9ac\uc640 \uc815\uac70\uc7a5",
        "\uccab \ud68c\uc218 \ud018\uc2a4\ud2b8",
        "\uc870\uc900\uacfc \uc774\ub3d9 \uc0ac\uaca9 \ubc0f \uc778\ubca4\ud1a0\ub9ac \uc785\ub825",
        "\uc870\uc900 \uac00\ub3c5\uc131\uacfc \ubaa9\ud45c \uc7ac\ud68d\ub4dd",
        "\uc591\ucabd \uc5c4\ud3d0\uc640 \uc881\uc740 \uc2e4\ub0b4",
        "\ucd1d\uad6c \uc55e \ubcbd\uc758 \uc0ac\uaca9 \ucc28\ub2e8",
        "\uc2dc\uac04 \ud589\ub3d9\uc758 \ub3d9\uc2dc \uc694\uccad\uacfc \uc911\ub2e8",
        "\ubc14\ub2e5 \uc90d\uae30\uc640 \uc2dc\uccb4 \uc870\uc0ac \uac70\ub9ac \ubc0f \uac00\ub9bc",
        "\uac1c\uc778 \ubcf4\uae09\uc758 \uc6a9\ub7c9 \ubd80\uc871",
        "\uad8c\ucd1d \uc7a5\ucc29\uacfc \ubcf4\uad00 \ubc0f \ud574\uc81c",
        "\ud035\uc2ac\ub86f \ub4f1\ub85d\uacfc \ubc88\ud638 \ud0a4 \uc0ac\uc6a9",
        "\ubcc4\ub3c4 \ud0c4\uc885 \uc120\ud0dd"
      ],
      "integration": [
        "V17",
        "V20",
        "V21",
        "V22",
        "V23"
      ],
      "references": [
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \uce74\uba54\ub77c\uc640 \uc0ac\uaca9 \uc870\uc791\uac10",
          "purpose": "TPS \uce74\uba54\ub77c\u00b7\uc870\uc900\u00b7\ud37c\uc9d0\u00b7\ubc18\ub3d9\uacfc \uc2dc\ud5d8\uac12 \uc870\uc808"
        },
        {
          "heading": "\ud0c4\uc57d",
          "purpose": "\ud0c4\uc885 \uc120\ud0dd, \uc7ac\uc7a5\uc804 \uc644\ub8cc\u00b7\uc911\ub2e8\uacfc \uc794\ud0c4 \uc815\uc0b0"
        },
        {
          "heading": "\uae30\uc808\uacfc \uc18c\uc0dd",
          "purpose": "\uae30\uc808 \uac10\uc18c, \uc18c\uc0dd \uc870\uac74\u00b7\uc911\ub2e8\u00b7\ubcf5\uadc0\uc640 \uc804\uc6d0 \uae30\uc808"
        },
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \ud68c\ubcf5\ud488",
          "purpose": "\ubcf8\uc778\u00b7\ub3d9\ub8cc \uc0ac\uc6a9, \uc644\ub8cc\u00b7\uc18c\ubaa8\uc640 \uc911\ub2e8\u00b7\ubbf8\uc18c\ubaa8"
        },
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785\uc758 \uc778\ubca4\ud1a0\ub9ac\uc640 \ud30c\ubc0d \ubc94\uc704",
          "purpose": "\uc2ac\ub86f\u00b7\ubb34\uac8c\u00b7\uc2a4\ud0dd, \ud035\uc2ac\ub86f\u00b7\uc7a5\ucc29\u00b7\uc2dc\uac04 \ud589\ub3d9\u00b7\ucc3d\uace0"
        },
        {
          "heading": "\ub808\uc774\ub4dc \uc778\ubca4\ud1a0\ub9ac \ud654\uba74 \uc870\uc791",
          "purpose": "\ub4dc\ub798\uadf8\u00b7\ub354\ube14\ud074\ub9ad\u00b7\uc218\ub7c9 \ub098\ub204\uae30\uc640 \uc6a9\ub7c9 \ubd80\uc871"
        },
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785\uc758 \uccab \ud68c\uc218 \ud018\uc2a4\ud2b8",
          "purpose": "\uac1c\uc778 \ud018\uc2a4\ud2b8 \uc0c1\ud0dc\uc640 \uc7ac\ub8cc \ucc28\uac10\u00b7\ucc3d\uace0 \ubcf4\uc0c1"
        },
        {
          "heading": "\uc5ed\ud560 \uacbd\uacc4\uc640 \uc5f0\uacb0",
          "purpose": "\uac1c\uc778 \uc0c1\ud0dc\u00b7\uc2a4\ub0c5\uc0f7\u00b7\ubcc0\uacbd API\uc640 \uc678\ubd80 \ud310\uc815\uc758 \uacbd\uacc4"
        }
      ]
    },
    {
      "name": "UI \ud074\ub77c\uc774\uc5b8\ud2b8 \uc2dc\uc2a4\ud15c",
      "path": "UI_\ud074\ub77c\uc774\uc5b8\ud2b8_\uc2dc\uc2a4\ud15c/06_UI_\ud074\ub77c\uc774\uc5b8\ud2b8_\uc2dc\uc2a4\ud15c.md",
      "section": "UI \ud074\ub77c\uc774\uc5b8\ud2b8 \uc2dc\uc2a4\ud15c \ub2f4\ub2f9 \uc791\uc5c5",
      "connections": [
        "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4 \ub2f4\ub2f9\uacfc \uc804 \ub2f4\ub2f9",
        "AI\uc640 \ud50c\ub808\uc774\uc5b4 \uc804\ud22c \ubc0f UI",
        "UI\uc640 \uae30\ub2a5 \ub2f4\ub2f9"
      ],
      "checks": [
        "\uc804\uc6d0 \uc900\ube44\uc640 \ud569\ub958 \ub9c8\uac10 \ubc0f \ucf54\uc5b4 \uc7a0\uae08 \ud574\uc81c",
        "\ud611\ub3d9 \uc0c1\ud0dc",
        "\ud0c8\ucd9c \ub300\uae30",
        "\uae30\ubcf8 \uc778\ubca4\ud1a0\ub9ac\uc640 \ud68c\uc218\ud488",
        "\ud68c\ubcf5\ud488",
        "\ucd5c\ub300 \uccb4\ub825\uc5d0\uc11c \ud68c\ubcf5\ud488",
        "\uac1c\uc778 \ud0c8\ucd9c\uacfc \uc5f0\uacb0 \uc885\ub8cc",
        "\uac1c\uc778 \uac70\uc810\uacfc \ub2e4\uc74c \ucd9c\uaca9",
        "\uc778\ubca4\ud1a0\ub9ac\uc640 \uc815\uac70\uc7a5",
        "\uccab \ud68c\uc218 \ud018\uc2a4\ud2b8",
        "\uc784\uc2dc \ud654\uba74",
        "\uc815\uac70\uc7a5 \uc900\ube44\uc640 \uc2e0\uaddc \ud569\ub958",
        "NPC \uc0c1\ud638\uc791\uc6a9 \uac70\ub9ac",
        "\uc870\uc900\uacfc \uc774\ub3d9 \uc0ac\uaca9 \ubc0f \uc778\ubca4\ud1a0\ub9ac \uc785\ub825",
        "\uc2dc\uac04 \ud589\ub3d9\uc758 \ub3d9\uc2dc \uc694\uccad\uacfc \uc911\ub2e8",
        "\uad8c\ucd1d \uc7a5\ucc29\uacfc \ubcf4\uad00 \ubc0f \ud574\uc81c",
        "\ud035\uc2ac\ub86f \ub4f1\ub85d\uacfc \ubc88\ud638 \ud0a4 \uc0ac\uc6a9",
        "\ubcc4\ub3c4 \ud0c4\uc885 \uc120\ud0dd"
      ],
      "integration": [
        "V17",
        "V20",
        "V21",
        "V22",
        "V23"
      ],
      "references": [
        {
          "heading": "\uc804\ud22c\uc640 \ud68c\uc218 \uc815\ubcf4 \ud45c\uc2dc",
          "purpose": "\uba85\uc911\u00b7\uba38\ub9ac \uba85\uc911, \ub3d9\ub8cc \uc0c1\ud0dc, \uc90d\uae30 \uc804 \ubb3c\ud488\uacfc \uc228\uae38 \uc815\ubcf4"
        },
        {
          "heading": "\ud035\uc2ac\ub86f \ub4f1\ub85d\uacfc \ubc88\ud638 \ud0a4 \uc0ac\uc6a9",
          "purpose": "\ub4f1\ub85d UI\u00b7\ubc88\ud638 \uc785\ub825\u00b7\uc2e4\uc81c \uc218\ub7c9\uacfc \uc0ac\uc6a9 \uc785\ub825\uc758 \uad6c\ubd84"
        },
        {
          "heading": "\ud0c4\uc57d",
          "purpose": "T\u00b7\ud720\u00b7Esc\uc640 \uc120\ud0dd \ud6c4\ubcf4\u00b7\uc7ac\uc7a5\uc804 \uc608\uc815\u00b7\uc7a5\uc804 \uc0c1\ud0dc \ud45c\uc2dc"
        },
        {
          "heading": "\ub808\uc774\ub4dc \uc778\ubca4\ud1a0\ub9ac \ud654\uba74 \uc870\uc791",
          "purpose": "\ub4dc\ub798\uadf8\u00b7\ub354\ube14\ud074\ub9ad\u00b7\uc6b0\ud074\ub9ad \ub098\ub204\uae30\uc640 \uac70\uc808 \uc0ac\uc720"
        },
        {
          "heading": "\uac1c\uc778 \ucc3d\uace0\uc758 \uac80\uc99d \ubc94\uc704",
          "purpose": "\ucc3d\uace0\uc9c0\uae30 UI\uc640 \uac1c\uc778 \ubc29\u00b7\ucea0\ud504\u00b7\uc815\uac70\uc7a5 \uc774\uc6a9 \ubc94\uc704"
        },
        {
          "heading": "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785\uc758 \uccab \ud68c\uc218 \ud018\uc2a4\ud2b8",
          "purpose": "NPC \uc218\ub77d\u00b7\uc81c\ucd9c\u00b7\uc644\ub8cc\u00b7\ubcf4\uc0c1 \uacb0\uacfc"
        },
        {
          "heading": "\ucf54\uc5b4\uc640 \ucd9c\uaca9",
          "purpose": "\ub4f1\uae09\u00b7\ucf54\uc5b4 \ubd80\uc871\u00b7\uc7a0\uae08\uacfc \uc900\ube44\u00b7\ub85c\ub529\u00b7\uc2dc\uc791\u00b7\ud0c0\uc774\uba38"
        },
        {
          "heading": "\uba40\ud2f0\uc640 \uc815\uac70\uc7a5",
          "purpose": "\ud30c\ud2f0 \uc774\ud0c8\u00b7\ud574\uc0b0\uacfc \uac1c\uc778 \uadc0\ud658\u00b7\uad00\uc804 \uc0c1\ud0dc"
        }
      ]
    }
  ],
  "scopePrefix": "\ubcf4\uc2a4\uc640 \uac1c\uc778 \uc0c1\uc790, \ucd94\uac00 \uc801 \uc885\ub958, \uac00\ubc29\uacfc \ubc29\uc5b4\uad6c"
}
'@ | ConvertFrom-Json
$startMarker = '<!-- PLAN_SYNC_START -->'
$endMarker = '<!-- PLAN_SYNC_END -->'
if ([string]::IsNullOrWhiteSpace($PlanRoot)) { $PlanRoot = $PSScriptRoot }
$root = [IO.Path]::GetFullPath($PlanRoot)

function Read-Utf8([string]$Path) {
    return $utf8.GetString([IO.File]::ReadAllBytes($Path)).TrimStart([char]0xFEFF).Replace("`r`n", "`n")
}

function Resolve-Local([string]$Relative) {
    $candidate = [IO.Path]::GetFullPath((Join-Path $root $Relative))
    if (-not $candidate.StartsWith($root + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Path outside PlanRoot: $Relative"
    }
    return $candidate
}

$source = Read-Utf8 (Resolve-Local $config.source)
$sections = @{}
$matches = [regex]::Matches($source, '(?m)^## ([^\r\n]+)$')
for ($i = 0; $i -lt $matches.Count; $i++) {
    $sectionName = $matches[$i].Groups[1].Value
    if ($sections.ContainsKey($sectionName)) { throw "Duplicate section: $sectionName" }
    $sectionEnd = $source.Length
    if ($i + 1 -lt $matches.Count) { $sectionEnd = $matches[$i + 1].Index }
    $sections[$sectionName] = $source.Substring($matches[$i].Index, $sectionEnd - $matches[$i].Index).TrimEnd()
}

$lineFeed = ([char]10).ToString()

$reading = @'
{
  "summarySection": "\uc774\ubc88 \uac1c\ubc1c \uc694\uc57d",
  "orderSuffix": " \uc791\uc5c5 \uc21c\uc11c",
  "detailTitle": "\uad6c\ud604\uc5d0 \ud544\uc694\ud55c \uc0c1\uc138 \uaddc\uce59",
  "detailNote": "\uc544\ub798\ub294 \uc774 \ub2f4\ub2f9\uc758 \uac1c\ubc1c\uc5d0 \ud544\uc694\ud55c \uae30\ubcf8\uae30\ud68d\uc11c \ubcf8\ubb38\uc785\ub2c8\ub2e4. \ub9c1\ud06c\ub97c \uc5f4\uc9c0 \uc54a\uace0 \uaddc\uce59\u00b7\uc2dc\ud5d8\uac12\u00b7\uc608\uc678\ub97c \ud655\uc778\ud560 \uc218 \uc788\ub3c4\ub85d \uc6d0\ubcf8\uc5d0\uc11c \ud568\uaed8 \ubc18\uc601\ud569\ub2c8\ub2e4. \ud6c4\uc18d \ub0b4\uc6a9\uc740 \uc774\ubc88 \ubaa9\ud45c\uc640 \ud3ec\ud568\u00b7\uc81c\uc678 \ubc94\uc704\uc5d0 \ub530\ub77c \uad6c\ubd84\ud569\ub2c8\ub2e4.",
  "referencesTitle": "\uc804\uccb4 \uae30\ud68d \ucc38\uace0",
  "connectionTitle": "\uc5f0\uacb0 \uc790\ub8cc\uc640 \ud604\uc7ac \ud569\uc758 \uc0c1\ud0dc",
  "kickoffTitle": "\ub2f4\ub2f9 \uc0b0\ucd9c\ubb3c\uacfc \ud604\uc7ac \uc0c1\ud0dc",
  "extraPurpose": "\ub2f4\ub2f9 \uad6c\ud604\uacfc \uc5f0\uacb0\uc5d0 \ud544\uc694\ud55c \uacf5\ud1b5 \uaddc\uce59",
  "extras": {
    "\ub124\ud2b8\uc6cc\ud06c \ucf54\uc5b4": [
      "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785\uc758 \uc778\ubca4\ud1a0\ub9ac\uc640 \ud30c\ubc0d \ubc94\uc704",
      "\uae30\uc808\uacfc \uc18c\uc0dd"
    ],
    "\ub808\ubca8\ub514\uc790\uc774\ub108": [
      "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785\uc758 \ucd9c\ubc1c\uc9c0 \ubcf4\uae09 \uad8c\ucd1d \ubd84\ubc30",
      "\ud0c8\ucd9c\uacfc \uc800\uc7a5",
      "\uac1c\uc778 \ubc29\uacfc NPC",
      "\uc5ed\ud560 \uacbd\uacc4\uc640 \uc5f0\uacb0"
    ],
    "AI \ud504\ub85c\uadf8\ub798\uba38": [
      "\ud0c4\uc57d",
      "\uae30\uc808\uacfc \uc18c\uc0dd"
    ],
    "\ud50c\ub808\uc774\uc5b4 \uc804\ud22c": [
      "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \uccab \uc801 \uad6c\uc131",
      "\ud0c8\ucd9c\uacfc \uc800\uc7a5",
      "\uac1c\uc778 \ubc29\uacfc NPC"
    ],
    "UI \ud074\ub77c\uc774\uc5b8\ud2b8 \uc2dc\uc2a4\ud15c": [
      "\uae30\uc808\uacfc \uc18c\uc0dd",
      "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \ud68c\ubcf5\ud488",
      "\ud0c8\ucd9c\uacfc \uc800\uc7a5",
      "\ucd08\uae30 \ud504\ub85c\ud1a0\ud0c0\uc785 \uce74\uba54\ub77c\uc640 \uc0ac\uaca9 \uc870\uc791\uac10",
      "\uc5ed\ud560 \uacbd\uacc4\uc640 \uc5f0\uacb0"
    ]
  }
}
'@ | ConvertFrom-Json

# Keep detailed extracts scoped to the role's implementation contracts.
$reading.extras.'AI 프로그래머' = @('AI 구현에 필요한 플레이어 피해와 상태 연결')
$levelRole = $config.roles | Where-Object { $_.name -eq '레벨디자이너' }
$levelRole.references = @($levelRole.references | Where-Object { $_.heading -ne '시간이 걸리는 행동과 상호작용' }) + @(
    [PSCustomObject]@{ heading = '레벨 구현에 필요한 상호작용 공간 조건'; purpose = '상호작용 거리·가림과 AI 이동에 필요한 공간 조건' }
)
$allHeadings = [regex]::Matches($source, '(?m)^(#{1,6}) ([^\r\n]+)$')
function Get-SourceSpan([string]$Title) {
    $positions = @(for ($i = 0; $i -lt $allHeadings.Count; $i++) {
        if ($allHeadings[$i].Groups[2].Value -ceq $Title) { $i }
    })
    if ($positions.Count -ne 1) { throw "Expected one source heading: $Title" }
    $position = $positions[0]
    $heading = $allHeadings[$position]
    $end = $source.Length
    for ($i = $position + 1; $i -lt $allHeadings.Count; $i++) {
        if ($allHeadings[$i].Groups[1].Value.Length -le $heading.Groups[1].Value.Length) {
            $end = $allHeadings[$i].Index
            break
        }
    }
    return [PSCustomObject]@{
        Begin = $heading.Index; End = $end; Level = $heading.Groups[1].Value.Length
        Text = $source.Substring($heading.Index, $end - $heading.Index).TrimEnd()
    }
}

function Get-SourceTable([string]$Text, [string]$Header) {
    $lines = $Text.Split([char]10)
    $positions = @(for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -ceq $Header) { $i }
    })
    if ($positions.Count -ne 1) { throw "Expected one source table: $Header" }
    $begin = $positions[0]
    if ($begin + 1 -ge $lines.Count -or $lines[$begin + 1] -notmatch '^\|(?:[ :\-]+\|)+$') {
        throw "Invalid source table separator: $Header"
    }
    $rows = @{}
    for ($i = $begin + 2; $i -lt $lines.Count -and $lines[$i].StartsWith('|'); $i++) {
        $key = $lines[$i].Trim('|').Split('|')[0].Trim()
        if ($rows.ContainsKey($key)) { throw "Duplicate source table row: $key" }
        $rows[$key] = $lines[$i]
    }
    return [PSCustomObject]@{ Header = $Header; Separator = $lines[$begin + 1]; Rows = $rows }
}

function Select-SourceRows($Table, [string[]]$Keys) {
    $selected = @($Table.Header, $Table.Separator)
    foreach ($key in $Keys) {
        if (-not $Table.Rows.ContainsKey($key)) { throw "Missing source table row: $key" }
        $selected += $Table.Rows[$key]
    }
    return ($selected -join $lineFeed)
}

if (-not $sections.ContainsKey($config.contextSection)) { throw "Missing source section: $($config.contextSection)" }
if (-not $sections.ContainsKey($config.integrationSection)) { throw "Missing source section: $($config.integrationSection)" }
$context = $sections[$config.contextSection]
$scopeParagraphs = @($context.Split([char]10) | Where-Object { $_.StartsWith($config.scopePrefix) })
if ($scopeParagraphs.Count -ne 1) { throw 'Expected one prototype scope paragraph' }
$kickoffTable = Get-SourceTable $context $config.kickoffHeader
$connectionTable = Get-SourceTable $context $config.connectionHeader
$criteriaTable = Get-SourceTable $context $config.criteriaHeader
$integrationTable = Get-SourceTable $sections[$config.integrationSection] $config.integrationHeader
$sourceReference = '../' + $config.source

$pending = @()
foreach ($role in $config.roles) {
    if (-not $sections.ContainsKey($role.section)) { throw "Missing source section: $($role.section)" }
    $references = @($config.format.referenceHeader, '|---|---|')
    $roleReferences = @($role.references)
    foreach ($title in $reading.extras.($role.name)) {
        $roleReferences += [PSCustomObject]@{ heading = $title; purpose = $reading.extraPurpose }
    }
    $detailSpans = @()
    foreach ($reference in $roleReferences) {
        if (-not [regex]::IsMatch($source, '(?m)^#{2,4} ' + [regex]::Escape($reference.heading) + '$')) {
            throw "Missing reference heading: $($reference.heading)"
        }
        $anchor = [regex]::Replace($reference.heading.ToLowerInvariant(), '[^\p{L}\p{N}\p{M}\s_-]', '')
        $anchor = [regex]::Replace($anchor, '\s+', '-')
        $references += '| [' + $reference.heading + '](' + $sourceReference + '#' + $anchor + ') | ' + $reference.purpose + ' |'
        $detailSpans += Get-SourceSpan $reference.heading
    }
    $details = @()
    foreach ($span in $detailSpans) {
        $parents = @($detailSpans | Where-Object {
            $_.Begin -le $span.Begin -and $_.End -ge $span.End -and
            ($_.Begin -lt $span.Begin -or $_.End -gt $span.End)
        })
        if ($parents.Count -eq 0) {
            $headingOffset = 3 - $span.Level
            $details += [regex]::Replace($span.Text, '(?m)^(#{1,6}) ', {
                param($match)
                return ('#' * ($match.Groups[1].Value.Length + $headingOffset)) + ' '
            })
        }
    }
    $workOrder = (Get-SourceSpan ($role.name + $reading.orderSuffix)).Text
    $workOrder = [regex]::Replace($workOrder, '\A[^\n]+\n+', '')
    $workOrder = [regex]::Replace($workOrder, '(?m)^##### ', '## ')
    $blocks = @(
        $sections[$reading.summarySection]
        $scopeParagraphs[0]
        $workOrder
        '### ' + $reading.connectionTitle
        (Select-SourceRows $connectionTable @($role.connections))
        $config.format.unresolvedNote
        '## ' + $reading.kickoffTitle
        (Select-SourceRows $kickoffTable @($role.name))
        $sections[$role.section]
        '## ' + $reading.detailTitle
        $reading.detailNote
        ($details -join ($lineFeed + $lineFeed))
        '## ' + $config.format.criteriaTitle
        $config.format.criteriaNote
        (Select-SourceRows $criteriaTable @($role.checks))
    )
    if (@($role.integration).Count -gt 0) {
        $blocks += '### ' + $config.format.inputTitle
        $blocks += Select-SourceRows $integrationTable @($role.integration)
    }
    $blocks += '## ' + $reading.referencesTitle
    $blocks += ($references -join $lineFeed)
    $generated = $startMarker + $lineFeed + $lineFeed + ($blocks -join ($lineFeed + $lineFeed)) + $lineFeed + $lineFeed + $endMarker
    $path = Resolve-Local $role.path
    $original = Read-Utf8 $path
    if ([regex]::Matches($original, [regex]::Escape($startMarker)).Count -ne 1 -or [regex]::Matches($original, [regex]::Escape($endMarker)).Count -ne 1) {
        throw "Expected one marker pair: $path"
    }
    $begin = $original.IndexOf($startMarker)
    $finish = $original.IndexOf($endMarker)
    if ($finish -le $begin) { throw "Invalid marker order: $path" }
    $next = $original.Substring(0, $begin) + $generated + $original.Substring($finish + $endMarker.Length)
    $pending += [PSCustomObject]@{ Path = $path; Text = $next; Changed = ($next -cne $original) }
}
$stale = @($pending | Where-Object { $_.Changed })
if ($Check) {
    if ($stale.Count -gt 0) {
        $stale | ForEach-Object { Write-Output ("OUTDATED " + $_.Path) }
        exit 1
    }
    Write-Output 'OK: all 5 personal documents match the planning source.'
    exit 0
}
foreach ($item in $stale) {
    [IO.File]::WriteAllText($item.Path, $item.Text, $utf8)
    Write-Output ("UPDATED " + $item.Path)
}
Write-Output ("Complete: " + $stale.Count + " changed; " + ($pending.Count - $stale.Count) + " unchanged.")
