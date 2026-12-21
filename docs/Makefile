# Minimal makefile for Sphinx documentation
#

# You can set these variables from the command line.
SPHINXOPTS    =

# Python interpreter used to run Sphinx. Running Sphinx as a module avoids the
# shebang of the sphinx-build/sphinx-autobuild scripts, which breaks when a
# virtual environment is moved. Override to select a specific environment, e.g.,
#   make PYTHON=/path/to/venv/bin/python html
PYTHON        ?= python3
SPHINXBUILD   = $(PYTHON) -m sphinx
SPHINXAUTOBUILD = $(PYTHON) -m sphinx_autobuild
SOURCEDIR     = source
BUILDDIR      = build

PAPER =
PAPEROPT_a4 = -D latex_paper_size=a4
PAPEROPT_letter = -D latex_paper_size=letter
ALL_SPHINXOPTS = -d $(BUILDDIR)/doctrees $(PAPEROPT_$(PAPER)) $(SPHINXOPTS) $(SOURCEDIR)

# Put it first so that "make" without argument is like "make help".
help:
	@$(SPHINXBUILD) -M help "$(SOURCEDIR)" "$(BUILDDIR)" $(SPHINXOPTS) $(O)

livehtml:
	$(SPHINXAUTOBUILD) -b html $(ALL_SPHINXOPTS) $(BUILDDIR)/html

clean:
	rm -rf $(BUILDDIR)/*

.PHONY: help clean Makefile

# Catch-all target: route all unknown targets to Sphinx using the new
# "make mode" option.  $(O) is meant as a shortcut for $(SPHINXOPTS).
%: Makefile
	@$(SPHINXBUILD) -M $@ "$(SOURCEDIR)" "$(BUILDDIR)" $(SPHINXOPTS) $(O)
#html:
#	$(SPHINXBUILD) -b html $@ "$(SOURCEDIR)" "$(BUILDDIR)/html" $(SPHINXOPTS)

