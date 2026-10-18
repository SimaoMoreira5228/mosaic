import MosaicCore.Proofs.StmtCond

namespace MosaicCore

theorem NoRefs.set_nil {c : Config} (h : NoRefs c) (a : Addr) {v : Val} (hv : v.refs = []) :
    NoRefs (c.withMem (c.mem.set a (some v))) :=
  ⟨fun y a' w hl hm => by
    simp only [Config.withMem_mem, Config.withMem_env, Mem.set_apply] at hl hm
    by_cases e : a' = a
    · simp [e] at hm
      rw [← hm]; exact hv
    · simp [e] at hm
      exact h.1 y a' w hl hm, h.2⟩

theorem run_consume (sigs : List Sig) (σ σ' : AState) (live : List Var) (target : Place)
    (h : checkStmt sigs σ live (.consume target) = .ok σ') :
    RunSpec sigs σ σ' (.consume target) := by
  obtain ⟨x, i, rfl, hl, hi, hlin, rfl⟩ := consume_inv h
  intro c rest fl hI hres
  have hR := hI.noRefs hres
  obtain ⟨envC, hE, hN, hA⟩ := hI
  obtain ⟨a, n, ctx, hel, hv, he, hcl⟩ := hE.split hN hl
  obtain ⟨v, hmv, hown⟩ := hv.avail hi
  have hle : ∀ y, ctx y + (Cnt.one a y) + n y + fl y ≤ 1 := fun y => by
    have := hA.le y
    rw [he] at this
    simpa using this
  have hna : n a = 0 := by have := hle a; simp at this; omega
  have hctxa : ctx a = 0 := by have := hle a; simp at this; omega
  have hfla : fl a = 0 := by have := hle a; simp at this; omega
  have hR1 : NoRefs (c.withKs rest) := hR.withKs rest
  have hres' : resolve (c.withKs rest) [] (.var x) = some (⟨a, []⟩, false) := by
    simp [resolve, hel]
  have hacc := accessRef_ok hR1 hres' [] .exclusive
  have hrd : c.mem.read ⟨a, []⟩ = some v := Mem.read_root hmv
  have hwr := Mem.write_root (w := .gone) hmv
  have hdef : step sigs (c.withKs (Task.run (.consume (.var x)) :: rest)) =
      (accessRef (c.withKs rest) [] [] .exclusive (.var x)).bind fun r =>
        (c.mem.read r).bind fun v => (ensure v.whole).bind fun _ =>
          (c.mem.write r .gone).bind fun m =>
            some (((c.withKs rest).withMem m).withKs (Task.consumeVal v :: rest)) := rfl
  have hstep : step sigs (c.withKs (Task.run (.consume (.var x)) :: rest)) =
      some ((c.withMem (c.mem.set a (some .gone))).withKs (Task.consumeVal v :: rest)) := by
    rw [hdef, hacc]
    simp only [Option.bind_some]
    rw [hrd]
    simp only [Option.bind_some, Owns.whole hown, ensure, hwr]
    rfl
  let c1 := c.withMem (c.mem.set a (some .gone))
  have hR2 : NoRefs c1 := hR.set_nil a rfl
  have hown1 : Owns c1.mem i.ty v n := Owns.frame hown (fun b hb => by
    have : b ≠ a := fun e => by subst e; omega
    simp [c1, this])
  have hrel := consume_ok sigs i.ty v n c1 rest hown1 hR2 (fun b => by have := hle b; omega)
  refine ⟨c1.withMem (c1.mem.erase n), ?_, ?_, rfl, rfl, rfl, ?_⟩
  · exact Reaches.step hstep hrel
  · have hm1 : ((c.mem.set a (some .gone)).erase n) a = some .gone := by
      simp [hna]
    have hEnew : EnvOK (c1.withMem (c1.mem.erase n)).mem
        (σ.update x fun j => { j with init := Init.moved, loans := [] }) c.env
        (ctx + Cnt.one a + 0) := by
      rw [AState.update_const σ x i _ hN hl]
      refine hcl _ { i with init := Init.moved, loans := [] } 0 (fun b hb => ?_)
        ⟨.gone, hm1, by simp, rfl⟩
      have h1 : b ≠ a := fun e => by subst e; omega
      have h2 : n b = 0 := by have := hle b; omega
      simp [c1, h1, h2]
    refine ⟨ctx + Cnt.one a + 0, hEnew, nodup_of_env hE hEnew hN, ?_⟩
    have h1 := hA.rewrite (c' := c1) (fun b => by
      by_cases e : b = a
      · subst e; simp [c1, hmv]
      · simp [c1, e]) rfl
    have h2 : Acct c1 ((ctx + Cnt.one a + 0 + fl) + n) :=
      h1.congr (Cnt.ext fun y => by simp [he] <;> omega)
    exact (h2.erase (c' := c1.withMem (c1.mem.erase n)) rfl rfl).congr
      (Cnt.ext fun y => by simp <;> omega)
  · intro b hb
    have h1 : b ≠ a := fun e => by subst e; omega
    have h2 : n b = 0 := by have := hle b; omega
    simp [c1, h1, h2]

end MosaicCore
